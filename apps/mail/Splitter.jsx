// Splitter.jsx — the handle on a pane's edge (layoutmodel.js has the rules): drag it to resize the pane, double-click it
// for the default width. While it is dragged only a guide line moves (SplitGhost, drawn once at the window's root): the
// panes get their new width when the button is released, so neither the list's rows nor the open message are laid out
// again on every pointer move.
import { View, useTheme, createStore, useStore, addListener, direction } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';
import { dragWidth, HANDLE } from './layoutmodel.js';

const ghost = createStore(null);          // { x } in the pointer's coordinates, while a handle is dragged

// at: 'end' — inside its pane, on the pane's end edge; 'start' — inside the next pane, on that pane's start edge (the
// list's own scroll bar sits on its end edge). grow: the pane this handle sizes grows toward the end edge (default) or
// toward the start edge (-1: a column sized from its start edge).
export function Splitter({ width, bounds, onCommit, label, at = 'end', grow = 1, live = null }) {
  const th = useTheme();
  const rtl = direction() === 'rtl';
  const drag = useRef(null);
  const [hot, setHot] = useState(false);
  const back = grow < 0 ? !rtl : rtl;
  useEffect(() => {
    const offMove = addListener('pointermove', (e) => {
      const d = drag.current;
      if (!d) return;
      d.w = dragWidth(d.start, d.x0, e.x, back, bounds);
      if (live) live(d.w); else ghost.set({ x: d.x0 + (back ? d.start - d.w : d.w - d.start) });
    });
    const offUp = addListener('pointerup', () => {
      const d = drag.current;
      if (!d) return;
      drag.current = null;
      ghost.set(null);
      setHot(false);
      if (d.w !== d.start) onCommit(d.w);
    });
    return () => { offMove(); offUp(); };
  });
  const side = (at === 'end') !== rtl ? 'right' : 'left';
  return (
    <View accessibilityRole="adjustable" accessibilityLabel={label} title={label}
      onMouseDown={(e) => { e.stopPropagation?.(); drag.current = { x0: e.x, start: width, w: width }; setHot(true); if (!live) ghost.set({ x: e.x }); }}
      onClick={(e) => e.stopPropagation?.()} onDoubleClick={(e) => { e.stopPropagation?.(); onCommit(null); }}
      onMouseEnter={() => setHot(true)} onMouseLeave={() => { if (!drag.current) setHot(false); }}
      style={{ position: 'absolute', top: 0, bottom: 0, [side]: 0, width: HANDLE, zIndex: 5, direction: 'ltr' }}>
      <View style={{ position: 'absolute', top: 0, bottom: 0, [side]: 0, width: 2, backgroundColor: hot ? th.accent : 'transparent', opacity: 0.7 }} />
    </View>
  );
}

// the guide line of the handle being dragged; rootX: the window root's left (lord.getLayout)
export function SplitGhost({ rootX = 0, top = 0 }) {
  const th = useTheme();
  const g = useStore(ghost);
  if (!g) return null;
  return <View style={{ position: 'absolute', left: Math.round(g.x - rootX) - 1, top, bottom: 0, width: 2, backgroundColor: th.accent, zIndex: 60, pointerEvents: 'none' }} />;
}
