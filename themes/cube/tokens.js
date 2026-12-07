// Tokens of the "Cube" theme: a reef seen through glass. Dark is a deep reef at dusk (#04131c), light a shallow lagoon;
// aqua (#3fd6e0) is the glass's light and coral (#ff7a59) the default accent. The base keys (text, accent, windowBg…) are
// the contract with apps (sdk/theme.js); the rest belongs to this theme.
import { lordosWallpapers } from '@lordos/sdk';

export const accents = {
  coral: '#ff7a59',
  aqua: '#3fd6e0',
  kelp: '#4cc38a',
  anemone: '#b689ff',
  sun: '#ffc857',
  shell: '#ff6f9c',
};

// Cube's own stills (assets/wallpapers/, rendered for LordOS by its own procedural reef scene: CREDITS.md there), at
// 1920×1080 with a 3840×2160 twin that wallpaperSrc picks on a bigger display, and LordOS's collection. name: English
// fallback; the shown name is the translation of nameKey (assets/locales/*/shell.json).
const still = (id, name) => ({ id, category: 'gradients', nameKey: `shell.wallpaper.${id}`, name, src: `assets/wallpapers/${id}.jpg`, thumb: `assets/wallpapers/thumbs/${id}.jpg`,
  variants: [{ w: 1920, h: 1080, src: `assets/wallpapers/${id}.jpg` }, { w: 3840, h: 2160, src: `assets/wallpapers/${id}@3840x2160.jpg` }] });
const reef = [still('reef-dusk', 'Reef at Dusk'), still('reef-lagoon', 'Lagoon')];
// The picture of someone who never chose one: the reef at dusk in dark mode, the lagoon in light. It must be the theme's
// tokens.defaultWallpaper (sdk/wallpapers.js), not only the shell's: the Overview's desktop strip, Settings → Wallpaper
// and the Control Center ask for it there, and fell back to LordOS's own picture while the desktop showed the reef.
export const reefWallpaper = (mode) => (mode === 'light' ? 'reef-lagoon' : 'reef-dusk');
export const wallpapers = [...reef, ...lordosWallpapers];

export const AQUA = '#3fd6e0';
export const CORAL = '#ff7a59';

export function makeTheme({ mode, accent, effects }) {
  const dark = mode === 'dark';
  const glass = effects !== false;
  return {
    mode,
    accent: accents[accent] || accents.coral,
    // the accent's name, for the pickers: the person's, or this theme's default when they never chose one
    accentName: accents[accent] ? accent : 'coral',
    accents,
    wallpapers,
    defaultWallpaper: reefWallpaper(mode),
    effects,
    text: dark ? '#e8fbff' : '#06303a',
    textDim: dark ? 'rgba(200,236,244,0.6)' : 'rgba(6,48,58,0.6)',
    windowBg: dark ? '#0b1e27' : '#f6fcfd',
    sidebarBg: dark ? '#0f2731' : '#e8f5f7',
    separator: dark ? 'rgba(160,240,255,0.12)' : 'rgba(6,48,58,0.10)',
    hover: dark ? 'rgba(63,214,224,0.12)' : 'rgba(6,48,58,0.06)',
    control: dark ? '#183a46' : '#d6ecf0',
    inputBg: dark ? '#0f2731' : '#ffffff',
    groupRadius: 12,
    // This theme's own:
    aqua: AQUA,
    coral: CORAL,
    // the floating pills, the reef and the panels: glass over the sea with Transparency on, solid with it off (#313's rule)
    menuBg: dark ? (glass ? 'rgba(6,40,52,0.62)' : '#082a36') : (glass ? 'rgba(240,252,255,0.66)' : '#e4f4f7'),
    menuText: dark ? '#e8fbff' : '#06303a',
    menuTextDim: dark ? 'rgba(232,251,255,0.55)' : 'rgba(6,48,58,0.5)',
    menuHover: dark ? 'rgba(63,214,224,0.22)' : 'rgba(6,48,58,0.08)',
    pillEdge: dark ? 'rgba(160,240,255,0.22)' : 'rgba(6,48,58,0.14)',
    panelBg: dark ? (glass ? 'rgba(8,34,44,0.86)' : '#0a2732') : (glass ? 'rgba(244,252,253,0.88)' : '#eef8fa'),
    windowBorder: dark ? 'rgba(160,240,255,0.22)' : 'rgba(6,48,58,0.16)',
    titleBg: dark ? '#0e2832' : '#e6f4f6',
    dockBg: dark ? (glass ? 'rgba(6,40,52,0.66)' : '#082a36') : (glass ? 'rgba(240,252,255,0.7)' : '#e4f4f7'),
    dockBorder: dark ? 'rgba(160,240,255,0.22)' : 'rgba(6,48,58,0.14)',
    lightOff: dark ? '#2b4a55' : '#bcd6dc',
    scrollThumb: dark ? 'rgba(160,240,255,0.32)' : 'rgba(6,48,58,0.3)',
    scrollThumbHover: dark ? 'rgba(160,240,255,0.5)' : 'rgba(6,48,58,0.45)',
    blur: glass ? 18 : 0,
  };
}
