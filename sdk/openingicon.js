// openingicon.js — openingIcon(Icon): an app's icon while the app opens (launching.js), dimmed and with a ring turning over it
// (still with Reduce motion). It takes the icon's place in the Dock's entries, so every desktop style shows it, a community
// one too, without drawing anything new. The ring is white on a dark disc: in the accent's blue it was lost over a blue icon.
import { createElement as h } from 'react';
import { View } from '@lordos/runtime';
import { Spinner } from './components.jsx';

const made = new WeakMap();
export function openingIcon(Icon) {
  if (typeof Icon !== 'function' && (typeof Icon !== 'object' || !Icon)) return Icon;
  let Opening = made.get(Icon);
  if (!Opening) {
    Opening = function OpeningIcon({ size, ...rest }) {
      const disc = Math.round(size * 0.62), pad = Math.max(1, Math.round(size * 0.07));
      return h(View, { style: { width: size, height: size } },
        h(View, { style: { width: size, height: size, opacity: 0.45 } }, h(Icon, { size, ...rest })),
        h(View, { style: { position: 'absolute', left: (size - disc) / 2, top: (size - disc) / 2, width: disc, height: disc, padding: pad, borderRadius: disc / 2,
          backgroundColor: 'rgba(14,14,20,0.72)', pointerEvents: 'none' } }, h(Spinner, { size: disc - 2 * pad, color: '#ffffff' })));
    };
    made.set(Icon, Opening);
  }
  return Opening;
}
