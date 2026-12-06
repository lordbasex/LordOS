// deskicons.js — Lord Classic's part of the desktop icons (sdk/deskicons.jsx draws them; index.jsx places one set per
// display between the wallpaper and the widgets; server/tests/classic_deskicons_scene checks them headless).
//
//   deskLook(theme)           the icons' look: Windows-like, one translucent square highlight over the icon and its label
//   deskMenuItems(ctx)        this desktop's own items of the right-click menu (Overview, Personalize, Add Widget, Display
//                             Settings; Wallpaper too when the theme draws the whole menu itself, with the icons off)
//   showDesktop()             Show desktop, which hands the keyboard to the desktop icons once the windows are gone
import {
  t, wm, openOverview, widgetPicker, displayAt, mainDisplay, toggleShowDesktop, deskIconsPrefs, setDesktopFocus,
} from '@lordos/sdk';

// The look: white labels with a soft shadow on the wallpaper; a selected item gets one light square over the icon and
// the label (the same fill on both, small radii), hover a fainter one, as on the Windows desktop. The rubber band is the
// accent, translucent, with its border.
export function deskLook(th = {}) {
  const accent = th.accent || '#2f6fed';
  const sel = 'rgba(255,255,255,0.26)';
  return {
    label: '#ffffff',
    labelShadow: '0 1px 2px rgba(0,0,0,0.9)',
    labelSel: '#ffffff',
    selFill: sel,
    selRadius: 3,
    iconSel: sel,
    iconRadius: 3,
    hover: 'rgba(255,255,255,0.13)',
    dropFill: 'rgba(255,255,255,0.32)',
    bandFill: hexAlpha(accent, 0.28),
    bandBorder: accent,
    tileFill: 'rgba(0,0,0,0.42)',
    tileText: '#ffffff',
  };
}

// '#rrggbb' → 'rgba(r,g,b,a)' (anything else is returned as it is)
export function hexAlpha(hex, a) {
  const m = /^#([0-9a-f]{6})$/i.exec(hex || '');
  if (!m) return hex;
  const n = parseInt(m[1], 16);
  return `rgba(${(n >> 16) & 255},${(n >> 8) & 255},${n & 255},${a})`;
}

// The desktop's own items ({ x, y } of the click). With the icons on they follow the SDK's (New Folder, Paste, Sort By…)
// and come before its Change Wallpaper… and Desktop Settings… (decision D5), so `wallpaper` is only asked for by the
// theme's own menu, which shows with the icons off.
export function deskMenuItems({ x, y, wallpaper = false } = {}) {
  return [
    { label: t('shell.desktops.overview'), onClick: () => openOverview() },
    '-',
    { label: t('shell.classic.personalize'), onClick: () => wm.open('settings', { args: { section: 'appearance' } }) },
    ...(wallpaper ? [{ label: t('shell.desktop.wallpaper'), onClick: () => wm.open('settings', { args: { section: 'wallpaper' } }) }] : []),
    { label: t('shell.widgets.add'), onClick: () => widgetPicker.set({ display: displayAt(x, y) || mainDisplay(), x, y }) },
    { label: t('shell.classic.displaySettings'), onClick: () => wm.open('settings', { args: { section: 'displays' } }) },
  ];
}

// Show desktop (❖D, the sliver at the taskbar's end): with the windows gone the desktop icons take the keyboard, as in
// Windows; bringing the windows back gives it to the front one again (sdk/windows.js lets go by itself).
export function showDesktop() {
  toggleShowDesktop();
  if (deskIconsPrefs().on && !wm.focused()) setDesktopFocus(true);
}
