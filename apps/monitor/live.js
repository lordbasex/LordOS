// live.js — (0.8.10.5) the samples as the chart tabs follow them, four times a second in front: what is on screen changes
// one by one. A tab is drawn once, inside <LiveSamples>; each number is a component of its own that reads the latest
// sample (useLive) and is drawn again only when its text changes, and the charts add the new samples to their pixels by
// themselves (Chart.jsx). Before, every sample drew the whole tab again: 250 nodes and 21 charts from nothing on the CPU
// tab of a 20-thread machine, 50 ms of the main thread each time (docs/MONITOR.md, "What a refresh costs").
import { createElement as h, createContext, memo, useContext, useEffect, useRef, useState } from 'react';
import { Text, createStore, useStore, useMonitor, followSamples, monitorSamples, locale } from '@lordos/sdk';

const Live = createContext(null);

// everyMs: how often what is inside follows the samples; paused: the window is out of sight (nothing moves, the history
// goes on). Its children are not drawn again by a sample.
export function LiveSamples({ everyMs, paused, children }) {
  const st = useRef(null);
  if (!st.current) st.current = createStore(monitorSamples.get());
  useMonitor({ everyMs: 0 });                    // keeps lord-server sampling
  useEffect(() => (paused ? undefined : followSamples(everyMs, (list) => st.current.set(() => list))), [everyMs, paused]);
  return h(Live.Provider, { value: st.current }, children);
}

// The store with the samples ([] outside <LiveSamples>): the charts follow it.
const NONE = createStore([]);
export const useLiveStore = () => useContext(Live) || NONE;

// The width of a box (a ref to a View) as laid out, 0 before that: looked at after each draw, at each sample (a component
// that follows them isn't drawn again when its window changes size) and, until it is known, every 50 ms.
export function useBoxWidth(box) {
  const store = useLiveStore();
  const [w, setW] = useState(0);
  const look = useRef(null);
  look.current = () => {
    if (!box.current) return;
    const nw = Math.round(lord.getLayout(box.current.id)[2]);
    if (nw > 0 && Math.abs(nw - w) > 1) setW(nw);
  };
  useEffect(() => { look.current(); });
  useEffect(() => store.subscribe(() => look.current()), [store]);
  useEffect(() => {
    if (w) return undefined;
    const id = setInterval(() => look.current(), 50);
    return () => clearInterval(id);
  }, [w]);
  return w;
}

// What select says of the latest sample: a text, a number or another plain value, never a new object (the component is
// drawn again when it changes). null before the first one.
export function useLive(select) {
  return useStore(useLiveStore(), (list) => (list.length ? select(list[list.length - 1]) : null));
}

// A text that follows the latest sample.
export function LiveText({ of, style }) {
  return h(Text, { style }, useLive(of));
}

// A part of a page that is drawn again only when one of deps changes (compared one by one, as useMemo's; what it shows
// and the theme among them) or the language or the region does. Its handlers are the ones of the last time it was drawn:
// they must hold with the same deps.
const Kept = memo(function Kept({ children }) { return children; },
  (a, b) => a.locale === b.locale && a.deps.length === b.deps.length && a.deps.every((x, i) => Object.is(x, b.deps[i])));
export function Same({ deps, children }) { return h(Kept, { deps, locale: useStore(locale) }, children); }
