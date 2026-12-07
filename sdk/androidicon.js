// androidicon.js — an Android app's icon in LordOS's native format (LordOS-bridge docs/ANDROID.md §3.2, mockup 5): the
// app's own picture filling LordOS's squircle, with the native shadow and a gloss over its top, and a small green "A"
// badge in the bottom end corner (mirrored in right to left). The same component in the launcher, Search, the Dock and
// a window's title bar. The picture is the PNG lord-droid-wm checked and left in ~/.local/share/lordos/android/icons/
// (only ever drawn by the engine's own PNG decoder, like any Linux app's icon); without one, the app's initial.
// Geometry: androidmodel.js iconGeometry.
import { createElement as h } from 'react';
import { View, Text, Image } from '@lordos/runtime';
import { direction, t } from './i18n.js';
import { iconSrc } from './iconsrc.js';
import { iconGeometry } from './androidmodel.js';

export const ANDROID_GREEN = '#3ddc84';

// The badge alone (the Store's cards put it on their own pictures)
export function AndroidBadge({ size = 32 }) {
  const g = iconGeometry(size, { rtl: direction() === 'rtl' }).badge;
  return h(View, { style: { position: 'absolute', [g.side]: g.offset, bottom: g.offset, width: g.size, height: g.size, borderRadius: g.size / 2,
    backgroundColor: ANDROID_GREEN, border: `${g.border}px solid rgba(0,0,0,0.55)`, alignItems: 'center', justifyContent: 'center' } },
  h(Text, { style: { fontSize: g.font, fontWeight: 800, color: '#0b3d1f', direction: 'ltr' } }, t('shell.android.badge')));
}

// The plate: the picture clipped to the squircle, the gloss and a hairline edge; `children` instead of a picture.
export function AndroidPlate({ size = 32, path = '', name = '?', legacy = false, children = null }) {
  const g = iconGeometry(size, { legacy });
  const initial = (String(name).trim()[0] || '?').toUpperCase();
  const inner = g.size - g.inset * 2;
  const pic = children || (path
    ? h(Image, { src: iconSrc(path, g.size), style: { width: inner, height: inner, objectFit: 'contain', borderRadius: g.inset ? inner * 0.2 : 0 } })
    : h(View, { style: { width: g.size, height: g.size, alignItems: 'center', justifyContent: 'center', background: 'linear-gradient(180deg, #4b5563, #1f2937)' } },
      h(Text, { style: { fontSize: g.size * 0.5, fontWeight: 700, color: '#fff' } }, initial)));
  return h(View, { style: { width: g.size, height: g.size, borderRadius: g.radius, boxShadow: g.shadow } },
    h(View, { style: { width: g.size, height: g.size, borderRadius: g.radius, overflow: 'hidden', alignItems: 'center', justifyContent: 'center',
      backgroundColor: g.inset ? '#ffffff' : 'transparent' } },
    pic,
    // the gloss: light over the top half, fading out (the engine's gradients have two stops)
    h(View, { style: { position: 'absolute', left: 0, top: 0, width: g.size, height: Math.round(g.size * 0.52),
      background: 'linear-gradient(180deg, rgba(255,255,255,0.32), rgba(255,255,255,0))' } }),
    g.size >= 40 ? h(View, { style: { position: 'absolute', left: 0, top: 0, width: g.size, height: g.size, borderRadius: g.radius,
      border: '1px solid rgba(255,255,255,0.16)' } }) : null));
}

// The whole icon: plate + badge
export function AndroidAppIcon({ size = 32, path = '', name = '?', legacy = false }) {
  return h(View, { style: { width: size, height: size } },
    h(AndroidPlate, { size, path, name, legacy }),
    h(AndroidBadge, { size }));
}

// One component per picture and name, so a list that renders again keeps its pictures (apps.js's Icon fields).
const made = new Map();
export function androidIcon(path, name) {
  const key = `${path}\u0000${name}`;
  let C = made.get(key);
  if (!C) {
    C = ({ size = 32 }) => h(AndroidAppIcon, { size, path, name });
    made.set(key, C);
    if (made.size > 512) made.delete(made.keys().next().value);
  }
  return C;
}
