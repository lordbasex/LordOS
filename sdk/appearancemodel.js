// appearancemodel.js — an app in a mode of its own (the pure part; server/tests/appearance_model_test.mjs).
//
// The desktop's theme gives every app its tokens for the system's mode (sdk/theme.js). An app whose person wants it
// always light or always dark (Mail: Settings → General → Appearance) draws its windows with the tokens this makes:
// the theme's own (its accent, shapes, radii, fonts) with LordOS's neutral colors of the chosen mode in place of the
// theme's colors. Only what the app draws changes: the window's frame, its title bar and the menu bar are the
// desktop's and keep the system's mode.
//
//   APPEARANCES                       ['system', 'light', 'dark']
//   appearanceOf(v)                   a valid choice ('system' for anything else)
//   appearanceTokens(tokens, choice)  the tokens to draw with: the same object when nothing changes

export const APPEARANCES = ['system', 'light', 'dark'];
export const appearanceOf = (v) => (APPEARANCES.includes(v) ? v : 'system');

// The base colors of sdk/theme.js's contract (DEFAULT_TOKENS) in each mode, LordOS's neutral look.
const MODE_COLORS = {
  dark: {
    text: '#f5f5f7', textDim: 'rgba(235,235,245,0.55)', windowBg: '#1f1f23', sidebarBg: '#26262b', separator: 'rgba(255,255,255,0.08)',
    hover: 'rgba(255,255,255,0.07)', control: '#3a3a40', inputBg: '#2c2c31', scrollThumb: 'rgba(255,255,255,0.32)', scrollThumbHover: 'rgba(255,255,255,0.5)',
  },
  light: {
    text: '#1d1d1f', textDim: 'rgba(60,60,67,0.6)', windowBg: '#ffffff', sidebarBg: '#f3f3f6', separator: 'rgba(0,0,0,0.08)',
    hover: 'rgba(0,0,0,0.05)', control: '#e3e3e8', inputBg: '#ffffff', scrollThumb: 'rgba(0,0,0,0.3)', scrollThumbHover: 'rgba(0,0,0,0.45)',
  },
};
// colors a style pack painted for the theme's own mode: the neutral look takes their place
const MODE_BOUND = { popupBg: null, toolbarBg: null, buttonBg: null, bevel: null, stateBorders: null };

export function appearanceTokens(tokens, choice) {
  const want = appearanceOf(choice);
  if (!tokens || want === 'system' || tokens.mode === want) return tokens;
  return { ...tokens, ...MODE_BOUND, ...MODE_COLORS[want], mode: want };
}
