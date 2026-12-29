// pagewidth.js — the room a page of Settings has: the window without the main column, a menu beside it
// (sdk/settingsmenu.jsx) and the page's own margins, for a page that puts two columns where they fit.
import { useWindowWidth, SETTINGS_MENU_W, SETTINGS_MENU_AT, spacing } from '@lordos/sdk';

// below SIDE_AT the main column hides behind a button in the title bar (index.jsx)
export const SIDE_AT = 700, SIDE_W = 220;
export function usePageWidth(menu = true) {
  const w = useWindowWidth() || 1000;
  return w - (w >= SIDE_AT ? SIDE_W : 0) - (menu && w >= SETTINGS_MENU_AT ? SETTINGS_MENU_W : 0) - 2 * (w >= SIDE_AT ? spacing.xxl : spacing.l);
}
