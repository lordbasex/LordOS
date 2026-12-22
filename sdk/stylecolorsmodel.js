// stylecolorsmodel.js — (0.8.10.3, GitHub #481) three optional Style settings, as plain data (tested by
// server/tests/style_colors_model_test.mjs). Each one is offered and applied only for a theme whose theme.json
// "supports" lists it (sdk/thememeta.js SUPPORTS): Flow and Classic do; a community theme opts in by declaring the name;
// any other theme never shows the row and never gets the effect, whatever settings.json says.
//
//   accentCustom   Style settings → General → Accent color → "+": an accent of the person's own (settings.accentCustom,
//                  '#rrggbb' or null) in place of the theme's presets. settings.accent stays a preset's name, so a theme
//                  without the name keeps its own preset; picking a preset clears the custom colour (accentPresetPatch).
//                  The SDK puts it in the tokens (styleTokens: ThemeProvider for the apps, the theme's makeTheme for
//                  its own chrome), with accentName 'custom' so no preset shows as chosen
//   focusBorder    Style settings → Windows → "Accent border on the active window": a border in the accent around the
//                  window that has the keyboard (settings.focusBorder { on, width }), drawn by the SDK's WindowShell
//                  around every window the theme frames, Linux (Wayland and Xwayland) windows included; off by default
//   widgetColor    Style settings → General → Widgets color: the desktop widgets' cards tinted with one colour
//                  (settings.widgetColor: null automatic, 'accent', or one of WIDGET_COLORS' names), and a widget's own
//                  colour from its right-click menu (opts.color: null = Default, the Style setting's; 'accent' or a
//                  name). One colour serves day and night: the card mixes it into the mode's own glass (widgetSurface),
//                  so the text keeps the mode's contrast
//
// New keys, all off or empty by default, so no migration: a LordOS before 0.8.10.3 ignores them.

export const STYLE_COLOR_SUPPORTS = Object.freeze(['accentCustom', 'focusBorder', 'widgetColor']);

const HEX = /^#[0-9a-fA-F]{6}$/;
export const validHex = (c) => typeof c === 'string' && HEX.test(c);
const has = (supports, key) => Array.isArray(supports) && supports.includes(key);

// ---- colour arithmetic ----
export function hexToRgb(hex) {
  if (!validHex(hex)) return null;
  const n = parseInt(hex.slice(1), 16);
  return [(n >> 16) & 255, (n >> 8) & 255, n & 255];
}
const byte = (v) => Math.max(0, Math.min(255, Math.round(v)));
export const rgbToHex = (r, g, b) => `#${[r, g, b].map((v) => byte(v).toString(16).padStart(2, '0')).join('')}`;
// a over b by f (0: b, 1: a)
export function mixHex(a, b, f) {
  const x = hexToRgb(a), y = hexToRgb(b);
  if (!x || !y) return validHex(b) ? b.toLowerCase() : null;
  const k = Math.max(0, Math.min(1, f));
  return rgbToHex(x[0] * k + y[0] * (1 - k), x[1] * k + y[1] * (1 - k), x[2] * k + y[2] * (1 - k));
}
// h 0..360, s and l 0..1
export function hslToHex(h, s, l) {
  const hh = ((h % 360) + 360) % 360 / 360;
  if (s <= 0) return rgbToHex(l * 255, l * 255, l * 255);
  const q = l < 0.5 ? l * (1 + s) : l + s - l * s, p = 2 * l - q;
  const ch = (t) => {
    let x = t;
    if (x < 0) x += 1;
    if (x > 1) x -= 1;
    if (x < 1 / 6) return p + (q - p) * 6 * x;
    if (x < 1 / 2) return q;
    if (x < 2 / 3) return p + (q - p) * (2 / 3 - x) * 6;
    return p;
  };
  return rgbToHex(ch(hh + 1 / 3) * 255, ch(hh) * 255, ch(hh - 1 / 3) * 255);
}
// relative luminance (WCAG), 0..1
export function luminance(hex) {
  const c = hexToRgb(hex);
  if (!c) return 0;
  const lin = (v) => { const x = v / 255; return x <= 0.03928 ? x / 12.92 : ((x + 0.055) / 1.055) ** 2.4; };
  return 0.2126 * lin(c[0]) + 0.7152 * lin(c[1]) + 0.0722 * lin(c[2]);
}
// black or white, whichever reads better on `hex` (the dot on a chosen swatch)
export const inkOn = (hex) => (luminance(hex) > 0.45 ? '#1d1d1f' : '#ffffff');
// A hex the person typed: '#' optional, three or six digits; null when it isn't one.
export function parseHex(text) {
  if (typeof text !== 'string') return null;
  const s = text.trim().replace(/^#/, '');
  if (/^[0-9a-fA-F]{6}$/.test(s)) return `#${s.toLowerCase()}`;
  if (/^[0-9a-fA-F]{3}$/.test(s)) return `#${s.split('').map((c) => c + c).join('').toLowerCase()}`;
  return null;
}

// ---- the custom accent ----
// The person's own accent when the running theme supports it, else null.
export function customAccentOf(s, supports) {
  return has(supports, 'accentCustom') && s && validHex(s.accentCustom) ? s.accentCustom.toLowerCase() : null;
}
// The tokens with the custom accent in place of the preset's (the same object when nothing changes).
export function styleTokens(tokens, s, supports) {
  const c = customAccentOf(s, supports);
  if (!c || !tokens || typeof tokens !== 'object') return tokens;
  if (tokens.accent === c && tokens.accentName === 'custom') return tokens;
  return { ...tokens, accent: c, accentName: 'custom' };
}
// GNOME's named accents (org.freedesktop.appearance accent names through the portal, sdk/theme.js syncPortal) and the
// one nearest a colour of the person's own, by distance in RGB.
const GNOME = { blue: '#3584e4', teal: '#2190a4', green: '#3a944a', yellow: '#c88800', orange: '#ed5b00', red: '#e62d42',
  pink: '#d56199', purple: '#9141ac', slate: '#6f8396' };
export function nearestGnomeAccent(hex) {
  const c = hexToRgb(hex);
  if (!c) return 'blue';
  let best = 'blue', dist = Infinity;
  for (const [name, h] of Object.entries(GNOME)) {
    const g = hexToRgb(h), d = (c[0] - g[0]) ** 2 + (c[1] - g[1]) ** 2 + (c[2] - g[2]) ** 2;
    if (d < dist) { dist = d; best = name; }
  }
  return best;
}
// What picking a preset or a colour of one's own writes.
export const accentPresetPatch = (name) => ({ accent: typeof name === 'string' ? name : null, accentCustom: null });
export const accentCustomPatch = (hex) => { const c = parseHex(hex); return c ? { accentCustom: c } : null; };
// The picker's swatches: 12 hues in 5 tones (rows light to dark), then a row of greys. Rows of 12.
export const PICKER_COLUMNS = 12;
export function pickerColors() {
  const tones = [[0.9, 0.78], [0.85, 0.66], [0.8, 0.55], [0.75, 0.44], [0.7, 0.32]];
  const out = [];
  for (const [s, l] of tones) for (let i = 0; i < PICKER_COLUMNS; i++) out.push(hslToHex(i * 30, s, l));
  for (let i = 0; i < PICKER_COLUMNS; i++) out.push(hslToHex(0, 0, 0.92 - i * (0.84 / (PICKER_COLUMNS - 1))));
  return out;
}
// The picker's arrow keys over the grid: the index after `key`, held inside it (left and right in the screen's order:
// the grid is drawn left to right in every language).
export function pickerMove(i, key, count = PICKER_COLUMNS * 6, cols = PICKER_COLUMNS) {
  const cur = Number.isInteger(i) && i >= 0 && i < count ? i : -1;
  if (cur < 0) return ['ArrowLeft', 'ArrowRight', 'ArrowUp', 'ArrowDown', 'Home', 'End'].includes(key) ? 0 : -1;
  switch (key) {
    case 'ArrowLeft': return cur % cols ? cur - 1 : cur;
    case 'ArrowRight': return cur % cols < cols - 1 && cur + 1 < count ? cur + 1 : cur;
    case 'ArrowUp': return cur - cols >= 0 ? cur - cols : cur;
    case 'ArrowDown': return cur + cols < count ? cur + cols : cur;
    case 'Home': return cur - (cur % cols);
    case 'End': return Math.min(count - 1, cur - (cur % cols) + cols - 1);
    default: return cur;
  }
}

// ---- the border on the active window ----
export const FOCUS_BORDER_WIDTHS = Object.freeze([1, 2, 3, 4, 6]);
export function focusBorderPrefs(v) {
  const o = v && typeof v === 'object' ? v : {};
  return { on: o.on === true, width: FOCUS_BORDER_WIDTHS.includes(o.width) ? o.width : 2 };
}
export const focusBorderPatch = (s, patch) => ({ focusBorder: { ...focusBorderPrefs(s && s.focusBorder), ...patch } });
// The width of the border a window gets now, 0 for none: the theme supports it, the person turned it on, the window
// has the keyboard and isn't full screen (it covers the display: nothing to tell it from) or in the overview.
export function focusBorderWidth(s, supports, { focused, fullscreen, overview } = {}) {
  if (!has(supports, 'focusBorder') || !focused || fullscreen || overview) return 0;
  const p = focusBorderPrefs(s && s.focusBorder);
  return p.on ? p.width : 0;
}
// Where it is drawn in WindowShell's outer box, whose frame is inset by `margin` (its resize edge): outside the frame
// when the edge has room for it (nothing of the window is covered, its corners rounded `radius` + width), else just
// inside the frame: a maximized window (no edge) and, with `inside`, a snapped one (outside, it would fall off the
// screen's edge, onto the next display or onto the window tiled beside it, and no longer tell which one is active).
export function focusBorderBox(width, margin, radius, inside = false) {
  const r = Math.max(0, Number(radius) || 0);
  if (!inside && margin >= width) { const at = margin - width; return { left: at, top: at, right: at, bottom: at, borderRadius: r > 0 ? r + width : 0 }; }
  return { left: margin, top: margin, right: margin, bottom: margin, borderRadius: r };
}

// ---- the widgets' colour ----
export const WIDGET_COLORS = Object.freeze({
  blue: '#0a84ff', purple: '#bf5af2', pink: '#ff375f', red: '#ff453a', orange: '#ff9f0a', yellow: '#ffd60a',
  green: '#30d158', teal: '#40c8e0', graphite: '#8e8e93',
});
export const WIDGET_COLOR_NAMES = Object.freeze(Object.keys(WIDGET_COLORS));
// A saved choice, cleaned: 'accent', a name of WIDGET_COLORS, or null (automatic: the card as it always was).
export const widgetColorChoice = (v) => (v === 'accent' || (typeof v === 'string' && Object.prototype.hasOwnProperty.call(WIDGET_COLORS, v)) ? v : null);
// The tint of a widget's card ('#rrggbb'), or null for the usual card.
export function widgetTint(s, opts, supports, accent) {
  if (!has(supports, 'widgetColor')) return null;
  const pick = widgetColorChoice(opts && opts.color) || widgetColorChoice(s && s.widgetColor);
  if (!pick) return null;
  if (pick === 'accent') return validHex(accent) ? accent.toLowerCase() : null;
  return WIDGET_COLORS[pick];
}
// The card in that tint for the mode: the colour mixed into the mode's glass, so a dark card stays dark and a light
// one light (the widget's text keeps its contrast) and one choice serves day and night.
export function widgetSurface(tint, dark) {
  if (!validHex(tint)) return null;
  const base = dark ? '#1c1c22' : '#fafafc';
  const glass = mixHex(tint, base, dark ? 0.42 : 0.3), solid = mixHex(tint, base, dark ? 0.36 : 0.24);
  const [r, g, b] = hexToRgb(glass), [sr, sg, sb] = hexToRgb(solid);
  return { bg: `rgba(${r},${g},${b},${dark ? 0.62 : 0.66})`, solid: `rgba(${sr},${sg},${sb},${dark ? 0.94 : 0.95})`,
    border: mixHex(tint, dark ? '#ffffff' : '#000000', 0.55) };
}
// The right-click menu's choices for a widget, in order: [value, locale key]. null: Default, the Style setting's.
export const widgetColorMenu = () => [[null, 'shell.widgets.color.default'], ['accent', 'shell.widgets.color.accent'],
  ...WIDGET_COLOR_NAMES.map((n) => [n, `shell.widgets.color.${n}`])];
