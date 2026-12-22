// theme.js — contract between themes and apps. The theme provides the tokens; apps use them
// with useTheme() and so look right with any theme.
import { setAndroidLook } from './androidlook.js';
import { createContext, createElement, useContext, useEffect, useRef } from 'react';
import { settings } from './settings.js';
import { createStore, useStore } from './store.js';
import { windowButtonsFor, gtkButtonLayout, gtkButtonStyle } from './windowbuttons.js';
import { runningTheme } from './runningtheme.js';
import { appearanceTokens } from './appearancemodel.js';
import { styleTokens, nearestGnomeAccent } from './stylecolorsmodel.js';

// Minimal tokens every theme must provide (see themes/README.md).
export const DEFAULT_TOKENS = {
  mode: 'dark',
  accent: '#0a84ff',
  text: '#f5f5f7',
  textDim: 'rgba(235,235,245,0.55)',
  windowBg: '#1f1f23',
  sidebarBg: '#26262b',
  separator: 'rgba(255,255,255,0.08)',
  hover: 'rgba(255,255,255,0.07)',
  control: '#3a3a40',
  inputBg: '#2c2c31',
  radius: 8,
  wallpapers: [],        // [{ id, nameKey (locale key), name (English fallback), src }]
  // Shape and style of the shared controls (sdk/components.jsx, sdk/controls.jsx). A theme changes
  // them to give every app its look without touching the apps (docs/DESIGN.md, "Theme tokens").
  controlRadius: 7,       // Button, TextInput, SearchField, Stepper, dialog buttons
  controlRadiusSmall: 6,  // small buttons, toolbar buttons, sidebar rows
  groupRadius: 10,        // GroupBox (inset forms)
  menuRadius: 8,          // MenuButton menus, tooltips use menuRadius - 2
  menuItemRadius: 5,
  menuHighlight: 'accent',  // 'accent': the hovered item is filled with the accent; 'subtle': a light fill
  selection: 'fill',      // SidebarItem: 'fill' (accent background) or 'indicator' (light fill and an accent bar)
  inputFocus: 'ring',     // TextInput: 'ring' (accent border) or 'underline' (accent line at the bottom)
  buttonBorder: false,    // Button: a 1 px border around neutral buttons
  popupBg: null,          // menus and tooltips; null = a light or dark surface for the mode
  focusRing: null,        // the ring around the control the keyboard is on (sdk/focus.js); null = the accent
  // Richer tokens (a style pack's look, docs/THEMES-GUIDE.md "Richer tokens"): plain JSON, null = LordOS's flat look.
  toolbarBg: null,        // the apps' toolbars: a colour or a 'linear-gradient(…)' (a toolbar "texture")
  buttonBg: null,         // neutral buttons: a colour or a gradient instead of `control`
  bevel: null,            // { light, dark }: neutral buttons drawn raised (light top and start edges, dark bottom and end);
                          // pressed ones (an active toolbar button) sunken
  stateBorders: null,     // { normal, hover, pressed, disabled }: the border of buttons and toolbar buttons per state
};

// The border of a button in a state from stateBorders (null: none), and the four sides of a bevel.
export function stateBorder(t, state) {
  const b = t && t.stateBorders;
  const c = b && (b[state] || (state === 'pressed' ? b.hover : null) || (state !== 'disabled' ? b.normal : null));
  return c ? { border: `1px solid ${c}` } : null;
}
export function bevelStyle(t, pressed) {
  const b = t && t.bevel;
  if (!b || !b.light || !b.dark) return null;
  const hi = pressed ? b.dark : b.light, lo = pressed ? b.light : b.dark;
  return { borderWidth: 1, borderTopColor: hi, borderLeftColor: hi, borderBottomColor: lo, borderRightColor: lo };
}

// The surface of menus, tooltips and popovers for a theme (popupBg, or one for the mode).
export const popupBg = (t) => t.popupBg || (t.mode === 'dark' ? '#2c2c31' : '#ffffff');

export const ThemeContext = createContext(DEFAULT_TOKENS);

// The tokens of the outermost provider, the theme's. The on-screen keyboard is mounted beside the
// theme's tree, not inside it (startShell's layers), and reads them here so it follows the mode and accent.
export const shellTokens = createStore(null);

// Isolated .lpk apps (another process) receive these same tokens live through the broker
// (lord.broker.publish, see docs/PRIVACY.md). Only the theme publishes them, not the app host.
let published = '';
function publishTokens(value) {
  try {
    if (typeof lord === 'undefined' || !lord.broker || typeof lord.broker.publish !== 'function') return;
    const json = JSON.stringify(value, (k, v) => (typeof v === 'function' ? undefined : v));
    if (json !== published) { published = json; lord.broker.publish('theme', json); }
  } catch (e) { /* non-serializable tokens */ }
}

// Linux apps (GTK, GNOME, Qt) read the mode, accent and title-bar button order through
// org.freedesktop.portal.Settings, served by lord-server (ui/portal.c). gtkButtons is the
// GTK order: traffic lights on the left, or buttons on the right in a taskbar-style theme, unless the person chose
// a side in Settings → Desktop & Dock → Title bars (sdk/windowbuttons.js, issue #58). gtkButtonStyle is their look,
// 'round' or 'flat' (gtkButtonStyle in sdk/windowbuttons.js): lord-server names the GTK theme by it.
const GNOME_ACCENTS = { azul: 'blue', violeta: 'purple', rosa: 'pink', naranja: 'orange', verde: 'green', grafito: 'slate',
  rojo: 'red', amarillo: 'yellow', turquesa: 'teal', celeste: 'blue' };
let portalSent = '';
// the side chosen for the running style (Style settings → Windows, per style since 0.8.9.6.3): Linux apps that draw
// their own title bar, and Chromium, Brave and Firefox with their tabs in it, take their buttons' side from here
const buttonsPref = () => { const me = runningTheme(); return windowButtonsFor(settings.get(), me.id, me.followsSide); };
function syncPortal(value) {
  try {
    if (typeof lord === 'undefined' || !lord.portal) return;
    const name = settings.get().accent || value.accentName || '';
    const hex = /^#[0-9a-f]{6}$/i.test(value.accent) ? value.accent : '#0a84ff';
    // (#481) a colour of the person's own: GNOME has named accents only, so the nearest of them
    const msg = { dark: value.mode !== 'light', accent: hex,
      accentName: value.accentName === 'custom' ? nearestGnomeAccent(hex) : GNOME_ACCENTS[name] || 'blue', buttons: gtkButtonLayout(buttonsPref(), value.gtkButtons),
      buttonStyle: gtkButtonStyle(value.gtkButtonStyle) };
    setAndroidLook(msg.dark, msg.accent);   // Android follows the same mode and accent (androidsys.js)
    const json = JSON.stringify(msg);
    if (json !== portalSent) { portalSent = json; lord.portal.set(msg); }
  } catch (e) { /* no portal */ }
}

// Settings every app's controls follow, carried with the tokens so isolated apps (which have no
// settings file of their own) get them too: the scroll bars' mode (Settings → Appearance → Show
// scroll bars, sdk/scrollbar.js) and reduce motion. Tokens the theme (or, in an isolated app, the
// published tokens) already carry win.
function settingTokens() {
  const s = settings.get();
  return { scrollBars: s.scrollBars || 'auto', reduceMotion: !!s.reduceMotion };
}

// Only the outermost provider, the theme's, speaks for the desktop: a nested one (Notes' light paper inside a dark
// desktop) changes the colors of its own subtree, never what Linux apps and isolated apps are told. Otherwise the
// portal's color scheme went light and back to dark on every render, and an app that follows it (Chrome's profile
// picker) flickered between the two.
//
// The value stays the same object while the tokens are equal (sameTokens): a theme makes its tokens again on every
// render of its root, and a new object made every component that reads useTheme() render again, in every open app.
export function ThemeProvider({ tokens, children }) {
  useStore(settings, (s) => `${s.scrollBars || 'auto'}|${!!s.reduceMotion}`);   // settingTokens(), when only they change
  useStore(settings, () => buttonsPref());   // the portal's button side (syncPortal below), when only it changes
  useStore(settings, (s) => s.accentCustom || '');   // the person's own accent (themeStyleTokens), when only it changes
  const outermost = useContext(ThemeContext) === DEFAULT_TOKENS;
  // the person's own accent goes into the theme's tokens only: a nested provider keeps what its app chose (it is made
  // from the theme's tokens, which already carry it)
  const own = { ...DEFAULT_TOKENS, ...settingTokens(), ...tokens };
  const made = outermost ? themeStyleTokens(own) : own;
  const kept = useRef(null);
  if (!kept.current || !sameTokens(kept.current, made)) kept.current = made;
  const value = kept.current;
  useEffect(() => { if (!outermost) return; publishTokens(value); shellTokens.set(value); }, [value, outermost]);
  // the portal also follows settings outside the tokens (the title bars' buttons): small, compared before it is sent
  useEffect(() => { if (outermost) syncPortal(value); });
  return createElement(ThemeContext.Provider, { value }, children);
}

// (0.8.10.3, GitHub #481) The tokens with the person's own accent (Style settings → Accent color → "+") in place of the
// preset's, when the running theme lists "accentCustom" in its theme.json "supports" (sdk/stylecolorsmodel.js); the
// same tokens otherwise. ThemeProvider applies it for the apps; a theme that draws its chrome from its own tokens (Flow,
// Classic: makeTheme) passes them through it too. In an isolated app no theme runs here: the published tokens already
// carry the colour.
export function themeStyleTokens(tokens, s = settings.get()) {
  return styleTokens(tokens, s, runningTheme().supports);
}

// Tokens are plain data (colors, sizes, lists of wallpapers): equal when every value is, a few levels down; functions
// and other objects by identity.
export function sameTokens(a, b, depth = 0) {
  if (Object.is(a, b)) return true;
  if (!a || !b || typeof a !== 'object' || typeof b !== 'object' || depth > 4) return false;
  if (Array.isArray(a) !== Array.isArray(b)) return false;
  if (Object.getPrototypeOf(a) !== Object.getPrototypeOf(b)) return false;
  const ka = Object.keys(a);
  if (ka.length !== Object.keys(b).length) return false;
  for (const k of ka) if (!Object.prototype.hasOwnProperty.call(b, k) || !sameTokens(a[k], b[k], depth + 1)) return false;
  return true;
}

export const useTheme = () => useContext(ThemeContext);

// An app in a mode of its own (appearancemodel.js): its windows' content drawn light or dark whatever the system's mode,
// or as the system ('system', the tokens untouched). Always a provider, so changing the choice never remounts the app.
export function AppAppearance({ appearance, children }) {
  const th = useContext(ThemeContext);
  return createElement(ThemeProvider, { tokens: appearanceTokens(th, appearance) }, children);
}

// A translucent line color (rgba) laid over an opaque one (#rrggbb), as one opaque color. A window of an
// app with a transparent background (the Terminal) has nothing behind its border and title separator,
// so those are drawn already mixed: otherwise what is behind the window shows through them.
export function solidOver(rgba, hex) {
  const m = /rgba?\(([\d.]+),\s*([\d.]+),\s*([\d.]+)(?:,\s*([\d.]+))?\)/.exec(String(rgba));
  const h = /^#([0-9a-f]{2})([0-9a-f]{2})([0-9a-f]{2})$/i.exec(String(hex));
  if (!m || !h) return rgba;
  const a = m[4] == null ? 1 : +m[4];
  const c = [1, 2, 3].map((i) => Math.round(+m[i] * a + parseInt(h[i], 16) * (1 - a)));
  return `rgb(${c[0]}, ${c[1]}, ${c[2]})`;
}
