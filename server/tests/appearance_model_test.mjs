// An app in a mode of its own (sdk/appearancemodel.js), from server/: node tests/appearance_model_test.mjs
import assert from 'node:assert/strict';
import { APPEARANCES, appearanceOf, appearanceTokens } from '../../sdk/appearancemodel.js';

let n = 0;
const ok = (c, m) => { assert.ok(c, m); n++; };
const eq = (a, b, m) => { assert.deepEqual(a, b, m); n++; };

eq(APPEARANCES, ['system', 'light', 'dark'], 'the three choices');
eq(['light', 'dark', 'system', 'auto', '', null, 7].map(appearanceOf), ['light', 'dark', 'system', 'system', 'system', 'system', 'system'], 'anything else is the system');

const dark = { mode: 'dark', accent: '#ff375f', text: '#fafafa', textDim: '#999', windowBg: '#101014', sidebarBg: '#18181c', separator: '#333', hover: '#222',
  control: '#333', inputBg: '#222', radius: 12, controlRadius: 9, toolbarBg: 'linear-gradient(#402, #201)', buttonBg: '#503', bevel: { light: '#fff', dark: '#000' },
  stateBorders: { normal: '#555' }, popupBg: '#201018', menuHighlight: 'subtle', wallpapers: [{ id: 'w' }], scrollBars: 'always' };
ok(appearanceTokens(dark, 'system') === dark, 'system: the same tokens');
ok(appearanceTokens(dark, 'dark') === dark, "the theme's own mode: the same tokens");
ok(appearanceTokens(dark, 'purple') === dark, 'an unknown choice: the same tokens');
eq(appearanceTokens(null, 'light'), null, 'no tokens');
const l = appearanceTokens(dark, 'light');
eq([l.mode, l.text, l.windowBg, l.sidebarBg, l.inputBg], ['light', '#1d1d1f', '#ffffff', '#f3f3f6', '#ffffff'], 'light colors');
eq([l.accent, l.radius, l.controlRadius, l.menuHighlight, l.scrollBars, l.wallpapers], ['#ff375f', 12, 9, 'subtle', 'always', [{ id: 'w' }]], "the theme's accent, shapes and settings stay");
eq([l.toolbarBg, l.buttonBg, l.bevel, l.stateBorders, l.popupBg], [null, null, null, null, null], "the theme's dark paint does not follow into light");
ok(dark.mode === 'dark' && dark.toolbarBg, 'the theme tokens are not changed');
const d = appearanceTokens({ ...l, mode: 'light' }, 'dark');
eq([d.mode, d.text, d.windowBg, d.control], ['dark', '#f5f5f7', '#1f1f23', '#3a3a40'], 'dark colors over a light theme');
// readable: the text and the window differ strongly in both modes
const lum = (hex) => { const v = parseInt(hex.slice(1), 16); return (0.299 * (v >> 16) + 0.587 * ((v >> 8) & 255) + 0.114 * (v & 255)) / 255; };
ok(Math.abs(lum(l.text) - lum(l.windowBg)) > 0.7 && Math.abs(lum(d.text) - lum(d.windowBg)) > 0.7, 'text stands out from the window');

console.log(`appearance-model-test: ${n} checks passed`);
