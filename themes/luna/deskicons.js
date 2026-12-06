// deskicons.js — Luna's part of the desktop icons (sdk/deskicons.jsx draws them; index.jsx places one set per display
// between the wallpaper and the widgets; server/tests/desk_icons_all_scene checks them headless in every theme).
//
//   deskLook(theme)      the icons' look, as on the desktops of 2001: white names with a dark shadow, a selected name on
//                        a solid accent box and a tinted square over its icon; the rubber band is the accent
//   deskMenuItems(ctx)   this desktop's own items of the right-click menu (Personalize, Add Widget, Display Settings;
//                        Wallpaper too when the theme draws the whole menu itself, with the icons off)
//   showDesktop()        Show desktop (❖D), which hands the keyboard to the desktop icons once the windows are gone
import { t, wm, widgetPicker, displayAt, mainDisplay, toggleShowDesktop, deskIconsPrefs, setDesktopFocus } from '@lordos/sdk';

// '#rrggbb' → 'rgba(r,g,b,a)' (anything else is returned as it is)
const hexAlpha = (hex, a) => {
  const m = /^#([0-9a-f]{6})$/i.exec(hex || '');
  if (!m) return hex;
  const n = parseInt(m[1], 16);
  return `rgba(${(n >> 16) & 255},${(n >> 8) & 255},${n & 255},${a})`;
};

export function deskLook(th = {}) {
  const accent = typeof th.accent === 'string' ? th.accent : '#316ac5';
  return {
    label: '#ffffff',
    labelShadow: '1px 1px 1px rgba(0,0,0,0.85)',
    labelSel: '#ffffff',
    selFill: accent,
    selRadius: 0,
    iconSel: hexAlpha(accent, 0.45),
    iconRadius: 0,
    hover: 'rgba(255,255,255,0.10)',
    dropFill: hexAlpha(accent, 0.5),
    bandFill: hexAlpha(accent, 0.25),
    bandBorder: accent,
    tileFill: 'rgba(0,0,0,0.42)',
    tileText: '#ffffff',
  };
}

// The desktop's own items ({ x, y } of the click). With the icons on they follow the SDK's (New Folder, Paste, Sort By…)
// and come before its Change Wallpaper… and Desktop Settings… (decision D5), so `wallpaper` is only asked for by the
// theme's own menu, which shows with the icons off.
export function deskMenuItems({ x, y, wallpaper = false } = {}) {
  return [
    { label: t('shell.classic.personalize'), onClick: () => wm.open('settings', { args: { section: 'appearance' } }) },
    ...(wallpaper ? [{ label: t('shell.desktop.wallpaper'), onClick: () => wm.open('settings', { args: { section: 'wallpaper' } }) }] : []),
    { label: t('shell.widgets.add'), onClick: () => widgetPicker.set({ display: displayAt(x, y) || mainDisplay(), x, y }) },
    { label: t('shell.classic.displaySettings'), onClick: () => wm.open('settings', { args: { section: 'displays' } }) },
  ];
}

// Show desktop (❖D): with the windows gone the desktop icons take the keyboard; bringing the windows back gives it to
// the front one again (sdk/windows.js lets go by itself).
export function showDesktop() {
  toggleShowDesktop();
  if (deskIconsPrefs().on && !wm.focused()) setDesktopFocus(true);
}
