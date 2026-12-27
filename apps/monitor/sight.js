// sight.js — what of the Monitor is in sight, so its live parts draw only that.
// (0.8.10) useOutOfSight: whether the Monitor's window is out of sight: minimized, on another desktop or wholly under
// an opaque window (sdk/windows.js useWindowsOutOfSight). Its live parts stop redrawing then (useMonitor's paused):
// a minimized Monitor on the CPU tab still drew its 21 charts every second, 50–75 ms each time on the main thread.
// (0.8.10) SightScroll and useInSight: a tab's ScrollView tells the charts in it where it is scrolled to, and a chart
// further than SIGHT_MARGIN pixels (sightmodel.js) from the part in sight is not drawn again (the CPU tab's per-core
// charts below the window, the Memory tab's chart under the list of apps). Where it is comes from the last layout: the
// chart's place in the scrolled content, which scrolling doesn't change, against the offset the ScrollView reports.
import { createElement as h, createContext, useContext, useEffect, useRef } from 'react';
import { ScrollView, createStore, useStore, useAppWindow, useWindowsOutOfSight } from '@lordos/sdk';
import { inSight } from './sightmodel.js';

export function useOutOfSight() {
  const id = useAppWindow()?.id || null;
  const hidden = useWindowsOutOfSight(id ? [id] : []);
  return !!id && hidden;
}

const Sight = createContext(null);
const NOWHERE = createStore(null);

// A ScrollView (same props) whose charts draw only near the part in sight.
export function SightScroll(props) {
  const scroll = useRef(null);
  const st = useRef(null);
  if (!st.current) st.current = { scroll, at: createStore(null), key: props.resetKey };
  // other content (resetKey): where it was scrolled to no longer says anything until the view reports again
  st.current.key = props.resetKey;
  const onScroll = (y, viewH) => {
    const v = st.current.at.get();
    if (!v || v.y !== y || v.h !== viewH || v.key !== st.current.key) st.current.at.set({ y, h: viewH, key: st.current.key });
    props.onScroll?.(y, viewH);
  };
  // the view goes back to the top for other content, and reports nothing if it already was there
  useEffect(() => {
    const v = st.current.at.get();
    if (v && v.key !== props.resetKey) st.current.at.set({ y: scroll.current ? scroll.current.offset() : 0, h: v.h, key: props.resetKey });
  }, [props.resetKey]);
  return h(Sight.Provider, { value: st.current }, h(ScrollView, { ...props, scrollRef: scroll, onScroll }));
}

function nearView(s, box, view) {
  if (!s || !view || view.key !== s.key || !box.current) return true;
  try {
    const b = lord.getLayout(box.current.id), c = lord.getLayout(s.scroll.current.inner.current.id);
    return inSight(b[1] - c[1], b[3], view);
  } catch (e) { return true; }
}

// Whether the box (a ref to a View) is near the part of its SightScroll in sight; outside one: always.
export function useInSight(box) {
  const s = useContext(Sight);
  return useStore(s ? s.at : NOWHERE, (view) => nearView(s, box, view));
}

// The same for what isn't drawn again by React as it scrolls or as the page around it changes: { near(), subscribe(fn) },
// asked each time and told of each scroll.
export function useSight(box) {
  const s = useContext(Sight);
  const me = useRef(null);
  if (!me.current) me.current = { near: () => nearView(me.current.s, box, (me.current.s ? me.current.s.at : NOWHERE).get()), subscribe: (fn) => (me.current.s ? me.current.s.at : NOWHERE).subscribe(fn) };
  me.current.s = s;
  return me.current;
}
