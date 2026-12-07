// androidicon.js — an Android app's icon in LordOS's native format (LordOS-bridge docs/ANDROID.md §3.2, mockup 5): the
// app's own picture filling LordOS's squircle, with the native shadow and a gloss over its top, and a small green "A"
// badge in the bottom end corner (mirrored in right to left). The same component in the launcher, Search, the Dock and
// a window's title bar.
// The picture is never the file lord-droid-wm exported: <Image src="android:<package>"> makes lord-server hand that file to
// lord-media, which decodes and re-encodes it (server/src/media/droidicon.c; AGENTS.md "Android app icons through
// lord-media"), and only that output is drawn. lord-server says how it went ("androidIcon" media event, sdk/media.js);
// until it says ok the plate shows the generic Android icon (the app's initial), and after a failure it stays generic.
// Geometry: androidmodel.js iconGeometry.
import { createElement as h } from 'react';
import { View, Text, Image } from '@lordos/runtime';
import { direction, t } from './i18n.js';
import { createStore, useStore } from './store.js';
import { iconGeometry, iconStateAfter, packageOk } from './androidmodel.js';

// package → true (the re-encoded icon is ready) | false (failed: the generic icon)
export const androidIconState = createStore({});
export function androidIconArrived(data) {
  const next = iconStateAfter(androidIconState.get(), data);
  if (next !== androidIconState.get()) androidIconState.set(() => next);
}

export const ANDROID_GREEN = '#3ddc84';

// The badge alone (the Store's cards put it on their own pictures)
export function AndroidBadge({ size = 32 }) {
  const g = iconGeometry(size, { rtl: direction() === 'rtl' }).badge;
  return h(View, { style: { position: 'absolute', [g.side]: g.offset, bottom: g.offset, width: g.size, height: g.size, borderRadius: g.size / 2,
    backgroundColor: ANDROID_GREEN, border: `${g.border}px solid rgba(0,0,0,0.55)`, alignItems: 'center', justifyContent: 'center' } },
  h(Text, { style: { fontSize: g.font, fontWeight: 800, color: '#0b3d1f', direction: 'ltr' } }, t('shell.android.badge')));
}

// The plate: the picture clipped to the squircle, the gloss and a hairline edge; `children` instead of a picture.
// pkg: the Android package whose re-encoded icon it shows ("" or a bad one: always the generic icon).
export function AndroidPlate({ size = 32, pkg = '', name = '?', legacy = false, children = null }) {
  const g = iconGeometry(size, { legacy });
  const initial = (String(name).trim()[0] || '?').toUpperCase();
  const inner = g.size - g.inset * 2;
  const want = !children && packageOk(pkg);
  const ok = useStore(androidIconState, (m) => (want ? m[pkg] === true : false));
  // the request itself: the node is there (invisible) until lord-server answers, so the icon is asked for once
  const pic = children || (ok
    ? h(Image, { src: `android:${pkg}`, style: { width: inner, height: inner, objectFit: 'contain', borderRadius: g.inset ? inner * 0.2 : 0 } })
    : h(View, { style: { width: g.size, height: g.size, alignItems: 'center', justifyContent: 'center', background: 'linear-gradient(180deg, #4b5563, #1f2937)' } },
      h(Text, { style: { fontSize: g.size * 0.5, fontWeight: 700, color: '#fff' } }, initial),
      want ? h(Image, { src: `android:${pkg}`, style: { position: 'absolute', left: 0, top: 0, width: 1, height: 1, opacity: 0 } }) : null));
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
export function AndroidAppIcon({ size = 32, pkg = '', name = '?', legacy = false }) {
  return h(View, { style: { width: size, height: size } },
    h(AndroidPlate, { size, pkg, name, legacy }),
    h(AndroidBadge, { size }));
}

// One component per package and name, so a list that renders again keeps its pictures (apps.js's Icon fields).
const made = new Map();
export function androidIcon(pkg, name) {
  const key = `${pkg}\u0000${name}`;
  let C = made.get(key);
  if (!C) {
    C = ({ size = 32 }) => h(AndroidAppIcon, { size, pkg, name });
    made.set(key, C);
    if (made.size > 512) made.delete(made.keys().next().value);
  }
  return C;
}
