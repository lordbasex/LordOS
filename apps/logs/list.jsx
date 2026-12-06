// list.jsx — Logs' list: only the rows in sight are drawn, so a hundred thousand rows scroll (index.jsx, hands.jsx).
import { View, useTheme, addListener } from '@lordos/sdk';
import { useEffect, useRef, useState } from 'react';

export const ROW = 22;

// Size of a box after layout (re-measured on every render).
export function useSize(ref, initial) {
  const [size, setSize] = useState(initial);
  useEffect(() => {
    const id = setTimeout(() => {
      if (!ref.current) return;
      const l = lord.getLayout(ref.current.id);
      const w = Math.round(l[2]), h = Math.round(l[3]);
      if (w > 0 && h > 0 && (Math.abs(w - size[0]) > 2 || Math.abs(h - size[1]) > 2)) setSize([w, h]);
    }, 20);
    return () => clearTimeout(id);
  });
  return size;
}

// ---- virtual list: draws only what is visible ----
export function VirtualList({ items, selected, onSelect, stick, onStick, renderRow }) {
  const t = useTheme();
  const box = useRef(null);
  const [h, setH] = useState(400);
  const [off, setOff] = useState(0);
  const total = items.length * ROW, max = Math.max(0, total - h);
  const y = stick ? max : Math.min(off, max);
  useEffect(() => {
    const id = setTimeout(() => { if (box.current) { const v = lord.getLayout(box.current.id)[3]; if (v > 0 && Math.abs(v - h) > 1) setH(v); } }, 30);
    return () => clearTimeout(id);
  });
  const scrollTo = (v) => {
    const c = Math.max(0, Math.min(max, v));
    setOff(c);
    onStick(c >= max - 2);
  };
  // dragging the scrollbar
  const drag = useRef(null);
  useEffect(() => {
    const offMove = addListener('pointermove', (e) => { if (drag.current) scrollTo(drag.current.y0 + ((e.y - drag.current.py) * total) / Math.max(1, h)); });
    const offUp = addListener('pointerup', () => { drag.current = null; });
    return () => { offMove(); offUp(); };
  });
  const first = Math.max(0, Math.floor(y / ROW) - 2), last = Math.min(items.length, Math.ceil((y + h) / ROW) + 2);
  const rows = [];
  for (let i = first; i < last; i++) rows.push(renderRow(items[i], i, i === selected, () => onSelect(i)));
  const bar = total > h ? Math.max(28, (h * h) / total) : 0;
  return (
    <View ref={box} onWheel={(e) => scrollTo(y + e.deltaY)} style={{ flex: 1, overflow: 'hidden' }}>
      <View style={{ position: 'absolute', left: 0, right: 0, top: first * ROW - y }}>{rows}</View>
      {bar > 0 && (
        <View accessibilityRole="none" onMouseDown={(e) => { drag.current = { py: e.y, y0: y }; }}
          style={{ position: 'absolute', right: 2, width: 7, borderRadius: 4, height: bar, top: (h - bar) * (y / (max || 1)),
            backgroundColor: t.mode === 'dark' ? 'rgba(255,255,255,0.3)' : 'rgba(0,0,0,0.28)' }} />
      )}
    </View>
  );
}
