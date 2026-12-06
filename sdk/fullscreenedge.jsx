// fullscreenedge.jsx — (0.8.9.6.4, full screen in its own desktop) a bar that gives way to a full-screen desktop: over a
// window full screen in its own desktop (sdk/windows.js useFullscreenBars) the bar slides out at its edge and the
// pointer resting on that edge brings it back over the window (sdk/barreveal.js useEdgeReveal), as a hidden Dock does.
// For a theme whose bar never hides otherwise (Classic's and Luna's taskbars); Flow's menu bar and Dock pass the same
// answer to their own reveal.
//
//   <FullscreenEdge display={d} edge="bottom" size={BAR_H} show={panelOpen}>{bar}</FullscreenEdge>
//     display  the display the bar is on (its box is the parent's: a View the size of that display)
//     edge     'top' | 'bottom' | 'left' | 'right', where the bar is
//     size     how far it reaches from that edge (its thickness)
//     show     kept in view while true (the start menu or a panel it opened)
import { createElement as h } from 'react';
import { View } from '@lordos/runtime';
import { useStore } from './store.js';
import { settings } from './settings.js';
import { useFullscreenBars } from './windows.js';
import { useEdgeReveal, useBarsHeld } from './barreveal.js';

// The bar's band on the display (with an 8 px margin inside), and the 2 px strip at the edge that brings it back.
export function edgeBand(d, edge, size, margin = 0) {
  const k = size + margin;
  if (edge === 'top') return { x: d.x, y: d.y, w: d.w, h: k };
  if (edge === 'left') return { x: d.x, y: d.y, w: k, h: d.h };
  if (edge === 'right') return { x: d.x + d.w - k, y: d.y, w: k, h: d.h };
  return { x: d.x, y: d.y + d.h - k, w: d.w, h: k };
}
const inside = (r, x, y) => x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h;
// The bar's offset when p of it (0 … 1) is in view: pushed out past its edge.
export function edgeOffset(edge, size, p) {
  const k = Math.round((1 - p) * (size + 2));
  if (edge === 'top') return { x: 0, y: -k };
  if (edge === 'left') return { x: -k, y: 0 };
  if (edge === 'right') return { x: k, y: 0 };
  return { x: 0, y: k };
}

export function FullscreenEdge({ display: d, edge = 'bottom', size = 40, show = false, children }) {
  const full = useFullscreenBars().split(',').includes(String(d?.id));
  const held = useBarsHeld();
  const reduce = useStore(settings, (s) => !!s.reduceMotion);
  const p = useEdgeReveal({
    enabled: full, may: full, dwell: 120, press: true, reduce, key: `${edge}:${size}:${d?.x},${d?.y},${d?.w},${d?.h}`,
    atEdge: (x, y) => !!d && inside(edgeBand(d, edge, 2), x, y),
    isOver: (x, y) => !!d && inside(edgeBand(d, edge, size, 8), x, y),
    show: !!show, hold: held,
  });
  // the same two nodes either way, so the bar is never mounted again when a full-screen desktop comes or goes; clipped
  // to its display, so a bar sliding out never shows on the display beside it; not laid out when wholly out
  const o = full ? edgeOffset(edge, size, p) : { x: 0, y: 0 };
  return h(View, { style: { position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, overflow: full ? 'hidden' : 'visible', pointerEvents: 'box-none',
    display: full && p <= 0 ? 'none' : 'flex' } },
  h(View, { style: { position: 'absolute', left: 0, top: 0, right: 0, bottom: 0, pointerEvents: 'box-none', transform: `translate(${o.x}px, ${o.y}px)` } }, children));
}
