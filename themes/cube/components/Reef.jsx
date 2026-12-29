// The reef: Cube's launcher. A shell button at the bottom start corner opens every app (Launcher.jsx), and an arc of glass
// bubbles along the bottom of the main display holds the pinned and open apps (the SDK's useDockEntries: the same list
// and "Keep in Dock" as a Dock), the Trash last. The arc rises in the middle like a reef's crest.
// It gives way to a window that covers it (it hides while a window is where it is, as the Dock's "only under windows") and
// to a full-screen desktop, and comes back when the pointer rests on the bottom edge (the SDK's useEdgeReveal). It lives
// in a box of its display's size that cuts what falls out of it, so nothing of it shows on a monitor below, and it isn't
// laid out while it is wholly out.
// Right to left the shell goes to the bottom right and the bubbles run the other way; the arc's geometry is physical
// (direction: 'ltr' with the order mirrored), so the pointer maths never meet a mirrored layout.
import * as SDK from '@lordos/sdk';
import { View, Text, Image, appName, t as tr, useDockCovered, useEdgeReveal, dockBadgeMetrics, direction, refreshTrash } from '@lordos/sdk';
import { memo, useEffect, useRef, useState } from 'react';

const useFullscreenBars = SDK.useFullscreenBars || (() => '');

export const ICON = 42;                  // an app's icon inside its bubble
const BUBBLE = ICON + 14;
const STEP = BUBBLE + 8;                 // centre to centre along the arc
const CREST = 16;                        // how much higher the middle bubble sits than the ends
const EDGE = 14;                         // from the display's bottom edge to the lowest bubble
export const SHELL = 52;
export const REEF_H = EDGE + BUBBLE + CREST + 10;

const Glyph = memo(function Glyph({ Icon, size }) { return Icon ? <Icon size={size} /> : null; });

// The shell: a scallop drawn with views (seven ribs fanning from the hinge), coral on glass.
export function ShellGlyph({ size, color }) {
  const ribs = 7, h = size * 0.7, w = size * 0.13;
  return (
    <View style={{ width: size, height: size, direction: 'ltr' }}>
      {Array.from({ length: ribs }, (_, i) => {
        const a = -54 + (108 / (ribs - 1)) * i;
        return (
          <View key={i} style={{ position: 'absolute', left: (size - w) / 2, top: size * 0.12, width: w, height: h, borderRadius: w / 2,
            backgroundColor: color, opacity: 0.92, transformOrigin: '50% 100%', transform: `rotate(${a}deg)` }} />
        );
      })}
      <View style={{ position: 'absolute', left: size * 0.36, top: size * 0.74, width: size * 0.28, height: size * 0.14, borderRadius: size * 0.05, backgroundColor: color }} />
    </View>
  );
}

export function TrashIcon({ size: s, full }) {
  return <Image src={`asset:icons/trash-${full ? 'full' : 'empty'}.png`} style={{ width: s, height: s }} />;
}

// Where bubble i of n sits: x from the arc's centre, lift above the lowest (a cosine crest).
export function arcPlace(i, n) {
  const mid = (n - 1) / 2;
  const u = n > 1 ? (i - mid) / Math.max(mid, 1) : 0;          // -1 … 1
  return { dx: (i - mid) * STEP, lift: Math.round(CREST * Math.cos((u * Math.PI) / 2)) };
}

// area: the main display. items: useDockEntries' list (with the launcher entry left out by the caller).
export function Reef({ t, items, running, onOpen, onContext, onShell, onShellContext, onTrash, onTrashContext, trashFull, area, keepOpen }) {
  useEffect(() => { refreshTrash(); }, []);
  const rtl = direction() === 'rtl';
  const list = [...items, { id: '__trash', trash: true }];
  const n = list.length;
  const width = (n - 1) * STEP + BUBBLE;
  const cx = area.x + area.w / 2;
  const top = area.y + area.h - REEF_H;
  const [hover, setHover] = useState(-1);
  const restRect = { x0: cx - width / 2, x1: cx + width / 2, y0: top, y1: area.y + area.h };
  const covered = useDockCovered(restRect, true);
  const full = useFullscreenBars().split(',').includes(String(area.id));
  const areaRef = useRef(area);
  areaRef.current = area;
  const rect = useRef(null);
  rect.current = { x0: Math.min(cx - width / 2, rtl ? area.x + area.w - SHELL - 24 : area.x), x1: Math.max(cx + width / 2, rtl ? area.x + area.w : area.x + SHELL + 24), y0: top, y1: area.y + area.h };
  const shown = useEdgeReveal({
    enabled: true, may: !!covered || full, key: 'reef', dwell: 120, hold: keepOpen || hover >= 0,
    atEdge: (x, y) => { const A = areaRef.current; return x >= A.x && x < A.x + A.w && y >= A.y + A.h - 2 && y < A.y + A.h; },
    isOver: (x, y) => { const r = rect.current; return !!r && x >= r.x0 - 8 && x < r.x1 + 8 && y >= r.y0 - 8 && y < r.y1 + 8; },
  });
  const drop = Math.round((1 - shown) * (REEF_H + 8));
  const shellX = rtl ? area.w - 16 - SHELL : 16;
  return (
    <View style={{ position: 'absolute', left: area.x, top: area.y, width: area.w, height: area.h, direction: 'ltr', overflow: 'hidden', pointerEvents: 'box-none',
      display: shown <= 0 ? 'none' : 'flex' }}>
      {/* the shell, at the bottom start corner */}
      <View accessibilityLabel={tr('shell.cube.reef')} onClick={onShell} onContextMenu={(e) => onShellContext?.({ x: e.x, y: e.y })}
        style={{ position: 'absolute', left: shellX, top: area.h - EDGE - SHELL + drop, width: SHELL, height: SHELL, borderRadius: SHELL / 2,
          backgroundColor: t.dockBg, backdropFilter: `blur(${t.blur}px)`, border: `1px solid ${t.dockBorder}`, alignItems: 'center', justifyContent: 'center',
          boxShadow: '0 8px 22px rgba(0,8,14,0.35)' }}>
        <ShellGlyph size={30} color={t.coral} />
      </View>
      {/* the arc of bubbles */}
      {list.map((app, k) => {
        const i = rtl ? n - 1 - k : k;
        const { dx, lift } = arcPlace(i, n);
        const lifted = hover === k ? 6 : 0;
        const x = Math.round(cx + dx - BUBBLE / 2);
        const y = area.y + area.h - EDGE - BUBBLE - lift - lifted + drop;
        const on = !app.trash && running.includes(app.id);
        const at = () => ({ x: x + BUBBLE / 2, y: y - 4 });
        return (
          <View key={app.id} accessibilityLabel={app.trash ? tr('shell.trash.name') : appName(app)}
            onMouseEnter={() => setHover(k)} onMouseLeave={() => setHover((h) => (h === k ? -1 : h))}
            onClick={() => (app.trash ? onTrash() : onOpen(app.id))}
            onContextMenu={() => (app.trash ? onTrashContext?.(at()) : onContext?.(app.id, at()))}
            style={{ position: 'absolute', left: x - area.x, top: y - area.y, width: BUBBLE, height: BUBBLE, borderRadius: BUBBLE / 2, alignItems: 'center', justifyContent: 'center',
              backgroundColor: t.dockBg, backdropFilter: `blur(${t.blur}px)`, border: `1px solid ${hover === k ? t.aqua : t.dockBorder}`,
              boxShadow: hover === k ? `0 0 16px ${t.mode === 'dark' ? 'rgba(63,214,224,0.35)' : 'rgba(63,214,224,0.45)'}` : '0 6px 16px rgba(0,8,14,0.3)' }}>
            {app.trash ? <TrashIcon size={ICON - 4} full={trashFull} /> : <Glyph Icon={app.Icon} size={ICON} />}
            {app.badge ? (() => {
              const b = dockBadgeMetrics(ICON);
              return (
                <View style={{ position: 'absolute', right: 0, top: 0, minWidth: b.height, height: b.height, paddingHorizontal: b.pad, borderRadius: b.height / 2,
                  backgroundColor: t.coral, alignItems: 'center', justifyContent: 'center', pointerEvents: 'none' }}>
                  <Text style={{ fontSize: b.font, fontWeight: 700, color: '#ffffff', whiteSpace: 'nowrap' }}>{app.badge}</Text>
                </View>
              );
            })() : null}
            {on ? <View style={{ position: 'absolute', left: BUBBLE / 2 - (app.attention ? 3 : 2), top: BUBBLE + 3, width: app.attention ? 6 : 4, height: app.attention ? 6 : 4,
              borderRadius: 3, backgroundColor: app.attention ? t.coral : t.aqua, pointerEvents: 'none' }} /> : null}
            {hover === k ? (
              <View style={{ position: 'absolute', left: BUBBLE / 2 - 90, top: -34, width: 180, alignItems: 'center', pointerEvents: 'none' }}>
                <View style={{ paddingHorizontal: 10, paddingVertical: 4, borderRadius: 10, backgroundColor: t.panelBg, border: `1px solid ${t.pillEdge}` }}>
                  <Text style={{ fontSize: 12, fontWeight: 600, color: t.text, whiteSpace: 'nowrap' }}>{app.trash ? tr('shell.trash.name') : appName(app)}</Text>
                </View>
              </View>
            ) : null}
          </View>
        );
      })}
    </View>
  );
}
