// style_colors_model_test.mjs — (0.8.10.3, GitHub #481) the optional Style colours (sdk/stylecolorsmodel.js): a custom
// accent, the accent border on the active window and the widgets' colour, each applied only for a theme whose theme.json
// "supports" lists it, all off by default.
// Run from server/: node tests/style_colors_model_test.mjs
import {
  STYLE_COLOR_SUPPORTS, validHex, parseHex, hexToRgb, mixHex, hslToHex, luminance, inkOn, customAccentOf, styleTokens, accentPresetPatch,
  accentCustomPatch, pickerColors, pickerMove, PICKER_COLUMNS, FOCUS_BORDER_WIDTHS, focusBorderPrefs, focusBorderPatch, focusBorderWidth,
  focusBorderBox, WIDGET_COLORS, WIDGET_COLOR_NAMES, widgetColorChoice, widgetTint, widgetSurface, widgetColorMenu, nearestGnomeAccent,
} from '../../sdk/stylecolorsmodel.js';
import { SUPPORTS, GENERAL_SUPPORTS, WINDOWS_SUPPORTS, cleanSupports } from '../../sdk/thememeta.js';

let ok = 0, bad = 0;
function eq(name, got, want) {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g === w) ok++;
  else { bad++; console.log(`FAIL ${name}\n  got  ${g}\n  want ${w}`); }
}
const ALL = ['accent', ...STYLE_COLOR_SUPPORTS];

// ---- the names ----
eq('the three names are SUPPORTS names', STYLE_COLOR_SUPPORTS.every((k) => SUPPORTS.includes(k)), true);
eq('General and Windows tabs list them', [GENERAL_SUPPORTS.includes('accentCustom'), GENERAL_SUPPORTS.includes('widgetColor'), WINDOWS_SUPPORTS.includes('focusBorder')], [true, true, true]);
eq('a community theme may declare them', cleanSupports(['widgetColor', 'focusBorder', 'accentCustom']), ['accentCustom', 'focusBorder', 'widgetColor']);

// ---- colours ----
eq('validHex', ['#0a84ff', '#0A84FF', '0a84ff', '#0a84f', '#0a84ffz', null, 7].map(validHex), [true, true, false, false, false, false, false]);
eq('parseHex: # optional, 3 or 6 digits, lower case', ['#0A84FF', '0a84ff', ' #abc ', 'abc', 'xyz', '#12345', '', null].map(parseHex),
  ['#0a84ff', '#0a84ff', '#aabbcc', '#aabbcc', null, null, null, null]);
eq('hexToRgb', [hexToRgb('#ff8000'), hexToRgb('nope')], [[255, 128, 0], null]);
eq('mixHex ends and middle', [mixHex('#ffffff', '#000000', 1), mixHex('#ffffff', '#000000', 0), mixHex('#ffffff', '#000000', 0.5)], ['#ffffff', '#000000', '#808080']);
eq('hslToHex primaries and grey', [hslToHex(0, 1, 0.5), hslToHex(120, 1, 0.5), hslToHex(240, 1, 0.5), hslToHex(0, 0, 0.5)], ['#ff0000', '#00ff00', '#0000ff', '#808080']);
eq('luminance black and white', [luminance('#000000'), Math.round(luminance('#ffffff') * 1000) / 1000], [0, 1]);
eq('inkOn: dark ink on yellow, white on blue', [inkOn('#ffd60a'), inkOn('#0a84ff'), inkOn('#000000')], ['#1d1d1f', '#ffffff', '#ffffff']);
eq('nearest GNOME accent', [nearestGnomeAccent('#3584e4'), nearestGnomeAccent('#e0303f'), nearestGnomeAccent('#2fa040'), nearestGnomeAccent('bad')], ['blue', 'red', 'green', 'blue']);

// ---- the custom accent ----
const s = { accent: 'verde', accentCustom: '#3A7BD5' };
eq('applied for a theme that lists accentCustom', customAccentOf(s, ALL), '#3a7bd5');
eq('never for one that does not (or says nothing)', [customAccentOf(s, ['accent']), customAccentOf(s, null), customAccentOf(s, [])], [null, null, null]);
eq('no colour, or a bad one: none', [customAccentOf({ accentCustom: null }, ALL), customAccentOf({ accentCustom: 'red' }, ALL), customAccentOf(null, ALL)], [null, null, null]);
const tok = { accent: '#30d158', accentName: 'verde', text: '#fff' };
eq('styleTokens puts it in with accentName custom', styleTokens(tok, s, ALL), { accent: '#3a7bd5', accentName: 'custom', text: '#fff' });
eq('styleTokens: the same object when nothing applies', [styleTokens(tok, s, ['accent']) === tok, styleTokens(tok, {}, ALL) === tok], [true, true]);
const done = styleTokens(tok, s, ALL);
eq('styleTokens is idempotent (the theme and ThemeProvider both apply it)', styleTokens(done, s, ALL) === done, true);
eq('the theme\'s preset is untouched by the custom colour', s.accent, 'verde');
eq('a preset clears the custom colour', accentPresetPatch('rosa'), { accent: 'rosa', accentCustom: null });
eq('a custom colour is cleaned, a bad one writes nothing', [accentCustomPatch('#ABCDEF'), accentCustomPatch('abc'), accentCustomPatch('blue')],
  [{ accentCustom: '#abcdef' }, { accentCustom: '#aabbcc' }, null]);

// ---- the picker ----
const pc = pickerColors();
eq('the picker: six rows of twelve valid colours, all different', [pc.length, pc.every(validHex), new Set(pc).size], [72, true, 72]);
eq('…its last row runs light to dark greys', [luminance(pc[60]) > luminance(pc[71]), hexToRgb(pc[65]).every((v, _, a) => v === a[0])], [true, true]);
eq('arrow keys: first key lands on the first swatch', [pickerMove(-1, 'ArrowRight'), pickerMove(-1, 'a')], [0, -1]);
eq('arrow keys move and stop at the edges', [pickerMove(0, 'ArrowLeft'), pickerMove(0, 'ArrowRight'), pickerMove(11, 'ArrowRight'), pickerMove(0, 'ArrowUp'),
  pickerMove(0, 'ArrowDown'), pickerMove(66, 'ArrowDown'), pickerMove(15, 'Home'), pickerMove(15, 'End')], [0, 1, 11, 0, 12, 66, 12, 23]);
eq('PICKER_COLUMNS', PICKER_COLUMNS, 12);

// ---- the border on the active window ----
eq('off by default; width 2', [focusBorderPrefs(undefined), focusBorderPrefs(null), focusBorderPrefs({})], [{ on: false, width: 2 }, { on: false, width: 2 }, { on: false, width: 2 }]);
eq('only true turns it on; only a listed width', [focusBorderPrefs({ on: 'yes', width: 5 }), focusBorderPrefs({ on: true, width: 4 })], [{ on: false, width: 2 }, { on: true, width: 4 }]);
eq('widths', [...FOCUS_BORDER_WIDTHS], [1, 2, 3, 4, 6]);
eq('focusBorderPatch keeps the other field', focusBorderPatch({ focusBorder: { on: true, width: 3 } }, { width: 6 }), { focusBorder: { on: true, width: 6 } });
const on = { focusBorder: { on: true, width: 3 } };
eq('the focused window gets it in a theme that lists it', focusBorderWidth(on, ALL, { focused: true }), 3);
eq('not in a theme that does not, not when off, not unfocused, full screen or in the overview',
  [focusBorderWidth(on, ['accent'], { focused: true }), focusBorderWidth(on, null, { focused: true }), focusBorderWidth({}, ALL, { focused: true }),
    focusBorderWidth(on, ALL, { focused: false }), focusBorderWidth(on, ALL, { focused: true, fullscreen: true }), focusBorderWidth(on, ALL, { focused: true, overview: true })],
  [0, 0, 0, 0, 0, 0]);
eq('outside the frame when the edge has room, corners grown by the width', focusBorderBox(3, 6, 12), { left: 3, top: 3, right: 3, bottom: 3, borderRadius: 15 });
eq('square corners stay square', focusBorderBox(2, 6, 0).borderRadius, 0);
eq('no edge (maximized): just inside the frame', focusBorderBox(3, 0, 0), { left: 0, top: 0, right: 0, bottom: 0, borderRadius: 0 });
eq('maximized keeps the frame\'s corners', focusBorderBox(3, 0, 12).borderRadius, 12);
eq('snapped: inside the frame, though the edge has room', focusBorderBox(3, 6, 12, true), { left: 6, top: 6, right: 6, bottom: 6, borderRadius: 12 });

// ---- the widgets' colour ----
eq('nine colours, valid', [WIDGET_COLOR_NAMES.length, Object.values(WIDGET_COLORS).every(validHex)], [9, true]);
eq('choices cleaned', ['accent', 'teal', 'chartreuse', null, undefined, '__proto__', 'toString'].map(widgetColorChoice), ['accent', 'teal', null, null, null, null, null]);
eq('automatic by default: no tint', widgetTint({}, {}, ALL, '#0a84ff'), null);
eq('the Style setting tints every card', widgetTint({ widgetColor: 'green' }, {}, ALL, '#0a84ff'), WIDGET_COLORS.green);
eq('a widget\'s own colour comes first', widgetTint({ widgetColor: 'green' }, { color: 'pink' }, ALL, '#0a84ff'), WIDGET_COLORS.pink);
eq('the accent, as the theme gives it', [widgetTint({ widgetColor: 'accent' }, {}, ALL, '#3A7BD5'), widgetTint({}, { color: 'accent' }, ALL, 'bad')], ['#3a7bd5', null]);
eq('never in a theme that does not list widgetColor', [widgetTint({ widgetColor: 'green' }, { color: 'pink' }, ['accent'], '#0a84ff'), widgetTint({ widgetColor: 'green' }, {}, null, '#0a84ff')], [null, null]);
const dk = widgetSurface('#30d158', true), lt = widgetSurface('#30d158', false);
eq('a surface for each mode', [!!dk && /^rgba\(/.test(dk.bg), !!lt && /^rgba\(/.test(lt.solid), widgetSurface('bad', true)], [true, true, null]);
const rgbOf = (c) => c.match(/\d+/g).slice(0, 3).map(Number);
const lum = (c) => luminance(`#${rgbOf(c).map((v) => v.toString(16).padStart(2, '0')).join('')}`);
eq('a dark card stays dark and a light one light, whatever the colour (the text keeps its contrast)',
  WIDGET_COLOR_NAMES.map((n) => [lum(widgetSurface(WIDGET_COLORS[n], true).solid) < 0.2, lum(widgetSurface(WIDGET_COLORS[n], false).solid) > 0.5]),
  WIDGET_COLOR_NAMES.map(() => [true, true]));
eq('the widget menu: Default, the accent, then the nine', widgetColorMenu().map(([v]) => v), [null, 'accent', ...WIDGET_COLOR_NAMES]);
eq('…each with a shell key', widgetColorMenu().every(([, k]) => /^shell\.widgets\.color\.[a-z]+$/.test(k)), true);

console.log(`style-colors-model: ${ok} passed, ${bad} failed`);
process.exit(bad ? 1 : 0);
