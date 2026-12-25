// Chart.jsx — gráfico de serie temporal del Monitor (como Chart.tsx de TangoOS): guías,
// eje Y, cruz y globo al pasar el mouse, y pausa mientras el mouse está encima.
// Se dibuja en píxeles (<Image pixels>) al ancho real de la caja; siempre de izquierda a
// derecha (el tiempo no se espeja en RTL).
import { View, Text, Image, useTheme, useLocale } from '@lordos/sdk';
import { memo, useEffect, useMemo, useRef, useState } from 'react';
import { canvas, drawArea, niceMax, AreaPlot } from './draw.js';
import { useBoxWidth, useLiveStore } from './live.js';
import { useInSight, useSight } from './sight.js';

// Two kinds of data: `values` and `times` (arrays the caller redraws it with), or (0.8.10.5) `pick` in each series, what
// it takes of a sample: the chart then follows the samples of its <LiveSamples> (live.js) by itself, adding each new one
// to its pixels (draw.js AreaPlot) and handing them to lord-server without React; it is only drawn again for a new
// scale, a new size or the pointer.
export const Chart = memo(function Chart(props) { return props.series[0]?.pick ? <LiveChart {...props} /> : <ValuesChart {...props} />; });

function ValuesChart({ series, height = 120, max, times, capacity = 240, ...rest }) {
  const box = useRef(null);
  const w = useBoxWidth(box);
  const [frozen, setFrozen] = useState(null);
  const data = frozen || { series, times };
  let peak = 1e-9;
  if (!max) for (const s of data.series) for (const v of s.values) if (v > peak) peak = v;
  const top = max || niceMax(peak);
  // (0.8.10) drawn only near the part of the tab in sight (sight.js); scrolled away, it keeps its last pixels
  const near = useInSight(box);
  const drawn = useRef(null);
  const fresh = useMemo(() => (w > 0 && near ? drawArea(canvas(w, height), data.series, top, capacity) : null), [w, height, data, top, capacity, near]);
  if (fresh) drawn.current = fresh;
  return <Frame {...rest} box={box} w={w} height={height} top={top} capacity={capacity} pixels={fresh || (near ? null : drawn.current)}
    frozen={frozen} onFreeze={(on) => setFrozen(on ? { series, times } : null)} />;
}

function LiveChart({ series, height = 120, max, capacity = 240, ...rest }) {
  const box = useRef(null), img = useRef(null);
  const store = useLiveStore();
  const w = useBoxWidth(box);
  const sight = useSight(box);
  const [frozen, setFrozen] = useState(null);
  const [top, setTop] = useState(max || 1);
  const [pixels, setPixels] = useState(null);       // the plot's canvas: the same object until the size changes
  const st = useRef(null);
  if (!st.current || st.current.plot.capacity !== capacity) st.current = { plot: new AreaPlot(capacity), last: null, vals: [] };
  const now = useRef(null);
  now.current = series;
  const key = series.map((s) => s.color).join('|');
  useEffect(() => {
    if (!(w > 0) || frozen) return undefined;
    const draw = () => {
      if (!sight.near()) return;                    // scrolled away: it catches up when it comes back
      const me = st.current, list = store.get(), all = now.current;
      if (!list.length) return;
      // the samples that came since the last time, from the newest back (none found: the whole list again)
      let k = 0;
      while (k < list.length && list[list.length - 1 - k] !== me.last) k++;
      const known = me.last && k < list.length && me.vals.length === all.length;
      if (known) {
        for (let i = list.length - k; i < list.length; i++) all.forEach((s, j) => me.vals[j].push(s.pick(list[i])));
        for (const v of me.vals) if (v.length > capacity) v.splice(0, v.length - capacity);
      } else me.vals = all.map((s) => list.slice(-capacity).map(s.pick));
      me.last = list[list.length - 1];
      const t = max || niceMax(Math.max(1e-9, ...me.vals.map((v) => Math.max(...v))));
      setTop(t);
      const had = me.plot.cv;
      if (!me.plot.draw(all.map((s, j) => ({ values: me.vals[j], color: s.color })), w, height, t, known ? k : -1)) return;
      if (me.plot.cv !== had || !img.current) setPixels(me.plot.cv);
      else lord.setProp(img.current.id, 'pixels', me.plot.cv);
    };
    draw();
    const offs = [store.subscribe(draw), sight.subscribe(draw)];
    return () => offs.forEach((off) => off());
  }, [store, sight, w, height, max, capacity, frozen, key]);
  const freeze = (on) => {
    const list = store.get().slice(-capacity);
    setFrozen(on ? { series: series.map((s) => ({ ...s, values: list.map(s.pick) })), times: list.map((m) => m.t) } : null);
  };
  return <Frame {...rest} box={box} img={img} w={w} height={height} top={top} capacity={capacity} pixels={pixels} frozen={frozen} onFreeze={freeze} />;
}

// The guides, the picture, the axis and what the pointer shows. frozen: { series: [{ label, color, values }], times }
// while the pointer is on it.
function Frame({ box, img, w, height, top, capacity, pixels, frozen, onFreeze, format, compact, bg }) {
  const t = useTheme();
  const { t: tr } = useLocale();
  const [hover, setHover] = useState(null);
  const data = frozen || { series: [], times: [] };
  const len = data.series[0]?.values.length || 0;
  const off = capacity - len;
  const onMove = (e) => {
    if (!w) return;
    const { x } = e.local(e.currentTarget);
    const i = Math.round((x / w) * (capacity - 1)) - off;
    setHover(i >= 0 && i < len ? i : null);
  };
  const hx = hover === null ? 0 : ((off + hover) / (capacity - 1)) * w;
  const ago = hover === null || !frozen ? 0 : Math.round((Date.now() - data.times[hover]) / 1000);
  const card = bg || t.windowBg;
  return (
    <View ref={box} style={{ height, direction: 'ltr' }}
      onMouseEnter={() => onFreeze(true)} onMouseMove={onMove}
      onMouseLeave={() => { onFreeze(false); setHover(null); }}>
      {[0.25, 0.5, 0.75].map((g) => (
        <View key={g} style={{ position: 'absolute', left: 0, right: 0, top: Math.round(height * g), height: 1, backgroundColor: t.separator }} />
      ))}
      {pixels && <Image ref={img} pixels={pixels} style={{ position: 'absolute', left: 0, top: 0, width: w, height }} />}
      {!compact && (
        <>
          <Text style={{ position: 'absolute', right: 2, top: -2, fontSize: 10, color: t.textDim, backgroundColor: card, paddingHorizontal: 3, borderRadius: 3 }}>{format(top)}</Text>
          <Text style={{ position: 'absolute', right: 2, top: Math.round(height / 2) - 7, fontSize: 10, color: t.textDim, backgroundColor: card, paddingHorizontal: 3, borderRadius: 3 }}>{format(top / 2)}</Text>
        </>
      )}
      {frozen && <Text style={{ position: 'absolute', left: 4, top: -2, fontSize: 10, fontWeight: 600, color: t.textDim }}>{tr('monitor.paused')}</Text>}
      {hover !== null && frozen && (
        <>
          <View style={{ position: 'absolute', left: Math.round(hx), top: 0, bottom: 0, width: 1, backgroundColor: t.textDim, pointerEvents: 'none' }} />
          {data.series.map((s) => (
            <View key={s.label} style={{ position: 'absolute', left: hx - 3.5, top: height - 1 - (Math.min(s.values[hover], top) / top) * (height - 3) - 3.5, width: 7, height: 7,
              borderRadius: 4, backgroundColor: s.color, border: `2px solid ${card}`, pointerEvents: 'none' }} />
          ))}
          <View style={{ position: 'absolute', top: 4, ...(hx > w * 0.6 ? { left: Math.max(0, hx - 160) } : { left: hx + 10 }), width: 150, padding: 8, borderRadius: 8,
            backgroundColor: t.mode === 'dark' ? 'rgba(40,42,48,0.96)' : 'rgba(255,255,255,0.97)', boxShadow: '0 8px 24px rgba(0,0,0,0.35)', gap: 2, pointerEvents: 'none', zIndex: 2 }}>
            <Text style={{ fontSize: 10, color: t.textDim, marginBottom: 2 }}>{ago <= 0 ? tr('monitor.now') : tr('monitor.agoSeconds', { n: ago })}</Text>
            {data.series.map((s) => (
              <View key={s.label} style={{ flexDirection: 'row', alignItems: 'center', gap: 6 }}>
                <View style={{ width: 7, height: 7, borderRadius: 2, backgroundColor: s.color }} />
                <Text style={{ flex: 1, fontSize: 11, color: t.text, whiteSpace: 'nowrap' }}>{s.label}</Text>
                <Text style={{ fontSize: 11, fontWeight: 600, color: t.text, whiteSpace: 'nowrap' }}>{format(s.values[hover])}</Text>
              </View>
            ))}
          </View>
        </>
      )}
    </View>
  );
}
