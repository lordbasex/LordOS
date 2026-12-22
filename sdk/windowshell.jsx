// windowshell.jsx — <WindowShell>: a window's node with invisible borders for resizing
// on all 4 sides and 4 corners, 6 px outside the frame and 3 px inside, with the
// cursor for each direction. Moving and resizing is done by lord-server in C (wm.beginMove/beginResize,
// docs/WINDOWS.md): the theme doesn't receive an event per frame.
//
//   <WindowShell win={w} style={{ borderRadius: 12, backgroundColor, overflow: 'hidden', boxShadow }}
//                onMouseDown={() => wm.focus(w.id)}>
//     <View onMouseDown={(e) => wm.beginMove(w.id)}>…title bar…</View>
//     <AppHost id={w.id} focused={focused} />
//   </WindowShell>
//
// A window of a hidden desktop that is still mounted (a LordOS app, useWindows mounted) stays here with
// display: none, so it keeps its state; in the overview the window takes its place in the grid.
import { createElement as h, useContext, useEffect, useRef } from 'react';
import { View } from '@lordos/runtime';
import { frameRadius } from './cornermodel.js';
import { useStore } from './store.js';
import { wm, windows, fxNodes, frameRadii, activeDesktop, windowChrome, leavingDesktop } from './windows.js';
import { focusBorderWidth, focusBorderBox } from './stylecolorsmodel.js';
import { ThemeContext } from './theme.js';
import { onDesktop, FIRST_DESKTOP } from './desktopmodel.js';
import { desktopFx } from './desktops.js';
import { OverviewCover, OverviewPlaceholder, useOverviewPlace } from './overview.jsx';
import { settings } from './settings.js';
import { direction, t } from './i18n.js';
import { WINDOW_BUTTON_KEYS } from './almahandsmodel.js';
import { appDeny } from './handsdeny.js';
import { windowButtonsFor, buttonsAtStart, buttonOrder, windowButtonSizePref, scaledBar, titleBarHeight, titleBarHeightPref, titleFontSize, fitInBar } from './windowbuttons.js';
import { runningTheme } from './runningtheme.js';

// Where a title bar's buttons go (issue #58; since 0.8.9.6.3 Settings → Appearance → Style settings → Windows, per
// style: sdk/windowbuttons.js windowButtonsFor). themeStart: the theme's own place (Flow true, Classic false), unless
// its theme.json says "windowButtonsDefault" (sdk/runningtheme.js); a theme that doesn't declare "windowButtonSide" in
// "supports" always gets its own place. atStart: first in the title bar's row;
// order: the buttons in the row's order ('close', 'minimize', 'maximize').
// size: Settings → Appearance → Window options → Window buttons ('small', 'normal', 'large', 'xlarge'; GitHub #151, #219), and
// px(n) a length of the theme's bar at that size (a button, a glyph, a gap): the hit areas change with what is drawn.
// (0.8.10) The bar's own height is not the scale's: Small makes it slim, and Style settings → Windows → Title bar
// height sets it in pixels for this style (sdk/windowbuttons.js titleBarHeight). px(n) of the theme's own bar height
// (the n its chrome gives titleBarPx) is that height, so a theme written before this follows it with no change; `bar`
// is the same number (undefined in a theme whose chrome never asks titleBarPx), font(n) the title's font size (one
// notch down at Small) and fit(n) a button's box held inside the bar.
let ownBar = null;                 // the theme's bar at the normal size: what its chrome last gave titleBarPx
const barNow = (own, s, themeId) => titleBarHeight(own, windowButtonSizePref(s), titleBarHeightPref(s, themeId));
export function useWindowButtons(themeStart) {
  const me = runningTheme();
  // every window's frame: only these settings, not all of them
  const pref = useStore(settings, (s) => windowButtonsFor(s, me.id, me.followsSide));
  const size = useStore(settings, windowButtonSizePref);
  if (ownBar == null) { try { windowChrome(); } catch (e) { /* no chrome yet */ } }
  const own = ownBar;
  const bar = useStore(settings, (s) => (own == null ? undefined : barNow(own, s, me.id)));
  const start = me.buttonsDefault ? me.buttonsDefault === 'left' : themeStart;
  const atStart = buttonsAtStart(pref, start, direction() === 'rtl');
  return { atStart, order: buttonOrder(atStart), size, bar, px: (n) => (bar != null && n === own ? bar : scaledBar(n, size)),
    font: (n) => titleFontSize(n, size), fit: (n, inset) => (bar == null ? n : fitInBar(n, bar, inset)) };
}
// The title bar's height outside React: a theme's chrome for configureWindows (sdk/windows.js), read when a window opens
// or the app resizes itself, so a Linux window gets its content size for the bar's height now. n: the theme's bar at
// the normal size.
export function titleBarPx(n) {
  ownBar = n;
  return barNow(n, settings.get(), runningTheme().id);
}
// The running theme's bar at the normal size, or null before its chrome asked (Settings: the height row's range).
export const themeTitleBar = () => { if (ownBar == null) { try { windowChrome(); } catch (e) { /* none */ } } return ownBar; };
// What a title bar's button is called (a screen reader, Hands' UI tree): spread on the button's own node by every
// theme, so "close this window" can be asked of an agent that reads names (docs/HANDS.md "Alma as a client": the short
// view offers them only when the order asks). kind: 'close' | 'minimize' | 'maximize'; a maximized window's is Restore.
export const windowButtonName = (kind, win) => ({ accessibilityRole: 'button',
  accessibilityLabel: t(WINDOW_BUTTON_KEYS[kind === 'maximize' && win && (win.maximized || win.snapped) ? 'restore' : kind] || WINDOW_BUTTON_KEYS.close) });
// <SeamCover color below />: the first child of a transparent app's title bar (the Terminal, manifest "transparent"),
// and of a bar under it. At 125 %, 150 % or 175 % the edges where the frame's border, the title bar, the separator and
// the app's first row meet fall inside a pixel; each box covers only part of that pixel and the window below them is
// transparent, so the row let the desktop through (a quarter of it at 150 %: a line across the window, GitHub #162).
// This box, painted first, goes under those edges: from 1 px above and beside the bar (under the frame's border) to
// `below` px past the bar's bottom edge (into what follows it), in the bar's color, so every one of those pixels is
// opaque. An opaque window doesn't need it: its own background is behind the seams. above={0} for a bar under the
// title bar (whose cover already reaches it), so it never paints over the title bar's buttons.
export function SeamCover({ color, below = 1, above = 1 }) {
  return h(View, { style: { position: 'absolute', left: -1, right: -1, top: -above, bottom: -below, backgroundColor: color, pointerEvents: 'none' } });
}

export const WINDOW_EDGE = 6;     // px of border outside the frame
const INSIDE = 3;                 // and inside
const CORNER = 16;

// [xdg edges, cursor, style]
const GRIPS = [
  [1, 'ns-resize', (t) => ({ left: CORNER, right: CORNER, top: 0, height: t })],
  [2, 'ns-resize', (t) => ({ left: CORNER, right: CORNER, bottom: 0, height: t })],
  [4, 'ew-resize', (t) => ({ top: CORNER, bottom: CORNER, left: 0, width: t })],
  [8, 'ew-resize', (t) => ({ top: CORNER, bottom: CORNER, right: 0, width: t })],
  [5, 'nwse-resize', () => ({ left: 0, top: 0, width: CORNER, height: CORNER })],
  [10, 'nwse-resize', () => ({ right: 0, bottom: 0, width: CORNER, height: CORNER })],
  [9, 'nesw-resize', () => ({ right: 0, top: 0, width: CORNER, height: CORNER })],
  [6, 'nesw-resize', () => ({ left: 0, bottom: 0, width: CORNER, height: CORNER })],
];

// The radius the theme's own frames were last drawn with (neither maximized, snapped nor a Linux app's own frame), and
// each window's radius while it was neither maximized nor snapped (sdk/cornermodel.js).
let themeRadius;
const ownRadius = new Map();
const CORNERS = ['borderTopLeftRadius', 'borderTopRightRadius', 'borderBottomLeftRadius', 'borderBottomRightRadius'];

// leaving: the theme's minimize effect is drawing the window on its way out.
export function WindowShell({ win, style, children, onMouseDown, resizable = true, leaving = false }) {
  const geo = wm.frame(win);
  const tv = useOverviewPlace(win.id);
  const active = useStore(activeDesktop);
  const here = onDesktop(win, active);
  // the CPU path's cube is turning this window's desktop away (sdk/cubeflat.js): drawn, folding, but takes no input
  const gone = useStore(leavingDesktop);
  const folding = !here && gone != null && gone !== active && !win.pip && (win.desktop ?? FIRST_DESKTOP) === gone;
  const fx = useStore(desktopFx);
  const m = resizable && !win.maximized && !tv ? WINDOW_EDGE : 0;
  const inner = useRef(null);
  if (!inner.current) inner.current = (n) => { if (n && n.id) fxNodes.set(win.id, n.id); else fxNodes.delete(win.id); };
  // the frame's corners (sdk/cornermodel.js): the theme's radius, a Linux window with its own frame rounded like the
  // theme's, a maximized or snapped one keeping the style's corners, and fullscreen square. Decided on render: a
  // style change when the window's state changes, nothing per frame.
  // A theme that rounds some corners only (Luna's top ones) has chosen: nothing is changed or noted (wm.cornerRadius
  // stays its borderRadius, which Screenshots rounds all four corners of a window capture with).
  const given = style?.borderRadius;
  const base = typeof given === 'number' ? given : 0;
  const perCorner = !!style && CORNERS.some((k) => k in style);
  const csd = !!win.args?.csd;
  const flat = !!(win.maximized || win.snapped || win.fullscreen);
  if (!flat && !perCorner && typeof given === 'number' && !csd) themeRadius = given;
  const radius = perCorner ? base : frameRadius({ given, csd, maximized: win.maximized, snapped: win.snapped, fullscreen: win.fullscreen,
    remembered: ownRadius.get(win.id), themeRadius });
  if (!flat) ownRadius.set(win.id, radius);
  const shape = !perCorner && radius !== base ? { borderRadius: radius, overflow: radius > 0 ? 'hidden' : style?.overflow } : null;
  useEffect(() => { frameRadii.set(win.id, radius); }, [win.id, radius]);
  useEffect(() => () => { frameRadii.delete(win.id); ownRadius.delete(win.id); }, [win.id]);
  const place = tv ? { transform: `translate(${tv.x - geo.x}px, ${tv.y - geo.y}px) scale(${tv.scale})`, transformOrigin: 'left top' } : fx && here ? fx : null;
  // (0.8.10.3, GitHub #481) the accent border on the window that has the keyboard: only in a theme that lists
  // "focusBorder" in its theme.json "supports", once the person turns it on (sdk/stylecolorsmodel.js). Every window the
  // theme frames gets it here, a Linux (Wayland or Xwayland) one and one that draws its own title bar too; drawn over the
  // edge outside the frame, so nothing of the window is covered (just inside it when maximized: no edge). Only the
  // window that gains or loses the keyboard draws again (a boolean read from the windows' store).
  const front = useStore(windows, () => wm.focused() === win.id);
  const accent = useContext(ThemeContext).accent;
  const bw = useStore(settings, (s) => focusBorderWidth(s, runningTheme().supports, { focused: front, fullscreen: win.fullscreen, overview: !!tv }));
  // not while the theme's effects move the frame (a desktop sliding, the minimize effect, the cube folding): the border
  // is on the outer box, which they don't move
  const ring = bw > 0 && !win.minimized && !place && !leaving && !folding ? focusBorderBox(bw, m, win.maximized || win.snapped ? 0 : radius) : null;
  return (
    // the press focuses the window in the capture phase: a sheet, a dialog or a control inside that stops the press still
    // brings its window forward, so the keyboard follows (a Linux window in front kept it while a Settings sheet was typed into)
    // handsDeny: a person-only app's window (sdk/handsdeny.js), its title bar and an isolated or Linux app's surface too
    <View ref={wm.frameRef(win.id, m)} lordWin={win.id} handsDeny={appDeny(win.app || win.id)} handsSurface={appDeny(win.app || win.id) ? `app:${String(win.app || win.id).split('#')[0]}` : undefined} onMouseDownCapture={tv ? undefined : onMouseDown}
      style={{ position: 'absolute', left: geo.x - m, top: geo.y - m, width: geo.w + 2 * m, height: geo.h + 2 * m, display: (here || folding) && (!win.minimized || tv || leaving) ? 'flex' : 'none', ...(tv ? { pointerEvents: 'box-none' } : folding ? { pointerEvents: 'none' } : null) }}>
      {/* protected (wm.setProtected, wm.open's `protected`): the whole window, its title bar included, is the protected fill
          in every capture, in its exact box and corners, through the overview's scale and the theme's effects */}
      <View ref={inner.current} protected={!!win.protected} style={{ position: 'absolute', left: m, top: m, right: m, bottom: m, ...style, ...shape, ...place }}>
        {tv ? h(OverviewPlaceholder, { win, scale: tv.scale }) : null}
        {children}
        {tv ? h(OverviewCover, { id: win.id, scale: tv.scale, radius: win.fullscreen ? 0 : 8 }) : null}
      </View>
      {ring ? <View style={{ position: 'absolute', ...ring, border: `${bw}px solid ${accent}`, pointerEvents: 'none' }} /> : null}
      {m > 0 && GRIPS.map(([edges, cursor, at]) => (
        <View key={edges} style={{ position: 'absolute', cursor, ...at(m + INSIDE) }}
          onMouseDown={(e) => { e.stopPropagation(); wm.focus(win.id); wm.beginResize(win.id, edges); }} />
      ))}
    </View>
  );
}
