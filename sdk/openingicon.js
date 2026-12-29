// openingicon.js — openingIcon(Icon): an app's icon while the app opens (launching.js), dimmed and with a ring turning over it
// (still with Reduce motion). It takes the icon's place in the Dock's entries, so every desktop style shows it, a community
// one too, without drawing anything new.
import { createElement as h } from 'react';
import { View } from '@lordos/runtime';
import { Spinner } from './components.jsx';

const made = new WeakMap();
export function openingIcon(Icon) {
  if (typeof Icon !== 'function' && (typeof Icon !== 'object' || !Icon)) return Icon;
  let Opening = made.get(Icon);
  if (!Opening) {
    Opening = function OpeningIcon({ size, ...rest }) {
      const ring = Math.round(size * 0.56);
      return h(View, { style: { width: size, height: size } },
        h(View, { style: { width: size, height: size, opacity: 0.45 } }, h(Icon, { size, ...rest })),
        h(View, { style: { position: 'absolute', left: (size - ring) / 2, top: (size - ring) / 2, pointerEvents: 'none' } }, h(Spinner, { size: ring })));
    };
    made.set(Icon, Opening);
  }
  return Opening;
}
