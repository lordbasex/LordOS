// barreveal.js — a bar or Dock that hides and comes back at its edge: one hook for Flow's Dock (Settings → Desktop &
// Dock → "Hide the Dock", #46) and for a menu bar hidden over a maximized window (settings.menuBar.hide,
// sdk/menubarmodel.js). The theme draws; this decides how much of it is in view.
//
//   useEdgeReveal(o)   → 0 (hidden) … 1 (in view), sliding
//     o.enabled        the thing may hide at all (false: always 1, nothing listens)
//     o.may            it may hide now (the Dock: always, or while a window covers it; a bar: a maximized window has it)
//     o.atEdge(x, y)   the pointer is on the edge that brings it back
//     o.isOver(x, y)   the pointer is on it (with its margin)
//     o.show           shown now and kept (one of its own menus or panels is open, from the keyboard too)
//     o.hold           never hidden while true, but not brought either (the pointer on an item, a drag, a panel
//                      anchored in it, any menu or pop-up of the shell: holdBars below)
//     o.force          brought now (the Dock while an app is dragged from the launcher)
//     o.dwell          how long the pointer rests on the edge first (ms; the Dock 120, a bar BAR_DWELL_MS)
//     o.press          true: a press is never the dwell (edgeDwells), and a press begun on the edge and pulled away
//                      from it brings it (edgePulled: a finger on a touchscreen); the Dock leaves it false, as before
//     o.blocked()      true while the edge must bring nothing (a window being dragged there to maximize it)
//     o.reduce         Reduce motion: no slide
//     o.key            anything that changes the edge (the Dock's position): the listeners start again
//
// The state changes only when crossing those limits: moving the pointer elsewhere draws nothing.
//
//   holdBars() → release     a menu, panel or pop-up of the shell is open: bars in view stay until it closes
//   useBarHold(on = true)    the same for a component, while it is mounted (and on)
//   useBarsHeld()            (a hook) whether anything holds them
import { useEffect, useRef, useState } from 'react';
import { addListener } from '@lordos/runtime';
import { createStore, useStore } from './store.js';
import { edgeDwells, edgePulled } from './menubarmodel.js';

const HIDE_MS = 500, COVER_MS = 300, SLIDE_MS = 180;

const holds = createStore(0);
export function holdBars() {
  let held = true;
  holds.set((n) => n + 1);
  return () => { if (held) { held = false; holds.set((n) => Math.max(0, n - 1)); } };
}
export function useBarHold(on = true) { useEffect(() => (on ? holdBars() : undefined), [!!on]); }
export const useBarsHeld = () => useStore(holds, (n) => n > 0);

export function useEdgeReveal(o) {
  const enabled = !!o.enabled, may = enabled && !!o.may;
  const [p, setP] = useState(may && !o.show ? 0 : 1);
  const want = useRef(!may || !!o.show);
  const live = useRef(o);
  live.current = o;
  const mayHide = useRef(may);
  mayHide.current = may;
  const api = useRef(null);
  useEffect(() => {
    if (!enabled) { want.current = true; setP(1); return undefined; }
    want.current = !mayHide.current || !!live.current.show;
    setP(want.current ? 1 : 0);
    let timer = 0, raf = 0, cur = want.current ? 1 : 0, px = -1, py = -1;
    let buttons = 0, pressEdge = false, pressX = 0, pressY = 0;
    const kept = () => !!live.current.show || !!live.current.hold;
    const animate = (to) => {
      cancelAnimationFrame(raf);
      if (live.current.reduce) { cur = to; setP(to); return; }
      const from = cur, t0 = performance.now();
      const step = (now) => {
        const k = Math.min(1, (now - t0) / SLIDE_MS), e = 1 - (1 - k) * (1 - k);
        cur = from + (to - from) * e;
        setP(cur);
        if (k < 1) raf = requestAnimationFrame(step);
      };
      raf = requestAnimationFrame(step);
    };
    const set = (on) => { if (want.current !== on) { want.current = on; animate(on ? 1 : 0); } };
    const stop = () => { if (timer) { clearTimeout(timer); timer = 0; } };
    const isOver = () => !!live.current.isOver && !!live.current.isOver(px, py);
    // hides after ms unless, by then, the pointer is on it, something of it is open or it may no longer hide
    const hideSoon = (ms) => {
      if (!timer) timer = setTimeout(() => { timer = 0; if (!kept() && mayHide.current && !isOver()) set(false); }, ms);
    };
    api.current = {
      show: () => { stop(); set(true); },
      // it started or stopped being allowed to hide (a window covers the Dock, a window is maximized under the bar)
      cover: (on) => {
        stop();
        if (!on) set(true);
        else if (want.current && !kept() && !isOver()) hideSoon(COVER_MS);
      },
      release: () => { if (want.current && mayHide.current && !isOver()) hideSoon(HIDE_MS); },
    };
    const offMove = addListener('pointermove', (e) => {
      px = e.x; py = e.y;
      const L = live.current;
      const edge = !!L.atEdge(e.x, e.y);
      if (!want.current) {
        if (!mayHide.current) return;
        if (L.press && buttons > 0) {
          // a press never dwells; one begun on the edge and pulled away from it brings the bar (a finger)
          stop();
          if (edgePulled(pressEdge, Math.hypot(e.x - pressX, e.y - pressY)) && !(L.blocked && L.blocked())) set(true);
          return;
        }
        const dwells = L.press ? edgeDwells(edge, buttons > 0, !!(L.blocked && L.blocked())) : edge;
        if (dwells && !timer) timer = setTimeout(() => { timer = 0; if (mayHide.current) set(true); }, L.dwell || 120);
        else if (!dwells) stop();
      } else if (!isOver() && !kept() && mayHide.current) hideSoon(HIDE_MS);
      else stop();
    });
    const offDown = addListener('pointerdown', (e) => {
      buttons = 1;                            // (not a count: a release the shell never hears must not leave it stuck)
      if (!live.current.press) return;
      px = e.x; py = e.y;
      pressEdge = !!live.current.atEdge(e.x, e.y); pressX = e.x; pressY = e.y;
      if (!want.current) stop();              // the click at the edge is the app's (a tab, a window button), not a dwell
    });
    const offUp = addListener('pointerup', () => { buttons = 0; pressEdge = false; });
    return () => { offMove(); offDown(); offUp(); stop(); cancelAnimationFrame(raf); api.current = null; };
  }, [enabled, o.key]);
  useEffect(() => { if (o.force && enabled) api.current?.show(); }, [!!o.force, enabled]);
  useEffect(() => { if (enabled) api.current?.cover(may); }, [may, enabled]);
  const keep = !!o.show, held = !!o.hold;
  useEffect(() => { if (enabled) { if (keep) api.current?.show(); else if (!held) api.current?.release(); } }, [keep, held, enabled]);
  return enabled ? p : 1;
}
