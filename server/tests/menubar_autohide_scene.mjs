// menubar_autohide_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): Flow's menu bar hidden over a
// maximized window (Settings → Desktop & Dock → Menu Bar → "Hide the menu bar when a window is maximized",
// settings.menuBar.hide). Two monitors side by side over the stub `lord` (the bundle's banner); <MenuBars> from
// themes/default/components/MenuBar.jsx and the real SDK's window store, configured as Flow does (a steady work area
// and the bar's strip; themes/default/index.jsx can't be imported without starting the shell). It checks that nothing
// changes with the mode 'never'; that with 'maximized' the work area stays the same and only the maximized window's
// frame takes the bar's strip, on its own display and desktop; that a floating window can't go above the work area;
// that the bar stays mounted but out of view; that the pointer resting on the top edge brings it back only after the
// dwell, never with a button down, and that a press begun on the edge and pulled down does; that a menu, any pop-up
// of the shell and the privacy panel keep it; that it goes when the pointer leaves; that the Overview shows it; and
// that restoring or minimizing gives the bar back with no window moved. One line per check: "ok <name>" or "FAIL …".
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { settings } from '../../sdk/settings.js';
import { windows, configureWindows, workAreaOf, wm, overviewShowing } from '../../sdk/windows.js';
import { MenuBars } from '../../themes/default/components/MenuBar.jsx';
import { makeTheme } from '../../themes/default/tokens.js';
import { ThemeProvider, hasBar, barHideMode, barHidePatch, useHiddenBars, hiddenBarIds, maxAreaOf, holdBars, BAR_DWELL_MS } from '../../sdk/index.js';

// node has no animation frames: lord-server's QuickJS does (server/src/ui/js.c)
globalThis.requestAnimationFrame = (fn) => setTimeout(() => fn(performance.now()), 16);
globalThis.cancelAnimationFrame = (id) => clearTimeout(id);

const { texts, styles, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = async (ms) => { await new Promise((res) => setTimeout(res, ms)); await flush(); };
const check = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  console.log(g === w ? `ok ${name}` : `FAIL ${name} got ${g}, want ${w}`);
};
const attached = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return parents.has(id); };
const textNodes = (s) => [...texts].filter(([id, v]) => v === s && attached(id)).map(([id]) => parents.get(id)).sort((a, b) => a - b);
const click = async (id) => {
  globalThis.__lordEvent('down', id, 10, 10, 0); await flush();
  globalThis.__lordEvent('up', id, 10, 10, 0); await flush();
};
// the pointer at a point of the screen over nothing of the shell's (a window, as lord-server reports it)
const pointer = async (x, y) => { globalThis.__lordEvent('move', 0, x, y, 0); await flush(); };

// the left monitor, and the main one on its right
const L = { id: 41, name: 'DP-1', x: 0, y: 0, w: 1920, h: 1080, scale: 100, main: false };
const M = { id: 42, name: 'DP-2', x: 1920, y: 0, w: 2560, h: 1440, scale: 100, main: true };
lord.screen.displays = [L, M];
lord.screen.width = 4480;
lord.screen.height = 1440;
globalThis.__lordScreen();

// Flow's work area without the Dock, and its bar's strip (themes/default/index.jsx areaFn / barStrip)
const MENU_H = 28;
const bar = (d) => (hasBar(d, true, rt.screen.mirror) ? MENU_H : 0);
configureWindows({ apps: [],
  workArea: (d) => ({ x: d.x, y: d.y + bar(d), w: d.w, h: d.h - bar(d) }),
  barStrip: (d) => (barHideMode(settings.get()) !== 'never' && bar(d) ? { edge: 'top', size: MENU_H } : null) });
const areaY = (d) => workAreaOf(d).y;

enableShellLayers();
const t = makeTheme({ mode: 'dark', accent: 'azul', effects: true });
function Scene() {
  const hidden = useHiddenBars();
  const all = rt.displays();
  return h(ThemeProvider, { tokens: t },
    h(MenuBars, { t, height: MENU_H, displays: all, every: true, mirror: false, hidden, focused: null, focusRect: null,
      control: null, clock: null, unread: false, onClock: () => {}, onControlCenter: () => {}, onLaunchpad: () => {} }));
}
rt.render(h(Scene));
await flush();
// a bar is in view when its search glyph hangs from no node that is not laid out (display: none) and its strip isn't
// slid out of its box
const inView = (id) => { for (let n = id; n; n = parents.get(n)) { const st = styles.get(n) || {}; if (st.display === 'none' || (typeof st.top === 'number' && st.top <= -MENU_H)) return false; } return true; };
// the bar's magnifiers, drawn (sdk/controls.jsx SearchGlyph, #589): the box that holds the handle, 6.4 × 1.7
const handles = () => [...styles].filter(([id, s]) => s.width === 6.4 && s.height === 1.7 && attached(id)).map(([id]) => id).sort((a, b) => a - b);
const searchGlyphs = () => handles().map((id) => parents.get(id));
const mounted = () => searchGlyphs().length;
const bars = () => searchGlyphs().filter(inView).length;
const down = async (x, y) => { globalThis.__lordEvent('down', 0, x, y, 0); await flush(); };
const up = async (x, y) => { globalThis.__lordEvent('up', 0, x, y, 0); await flush(); };
const DWELL = BAR_DWELL_MS;

// a window maximized on the main display, the mode 'never': as before
windows.set([{ id: 'files', app: 'files', x: 2100, y: 200, w: 900, h: 600, desktop: 1, maximized: true }]);
await flush();
check('never: the main display keeps the bar\'s height', areaY(M), 28);
check('never: the maximized window starts below the bar', wm.frame(wm.get('files')).y, 28);
check('never: both bars in view, none hidden', [bars(), hiddenBarIds()], [2, []]);

// 'maximized': the work area is the same; only the maximized window takes the strip; the left display keeps its bar
settings.set(barHidePatch(settings.get(), 'maximized'));
await wait(20);
check('on: the work area does not change', [areaY(M), workAreaOf(M).h, areaY(L)], [28, 1412, 28]);
check('on: the maximized window covers the top', wm.frame(wm.get('files')), { x: 1920, y: 0, w: 2560, h: 1440 });
check('on: the area a maximized window fills, per display', [maxAreaOf(M).y, maxAreaOf(L).y], [0, 0]);
check('on: only the main display\'s bar is hidden', hiddenBarIds(), [42]);
check('on: that bar is out of view but still mounted', [bars(), mounted()], [1, 2]);

// a floating window can't be moved above the work area while the bar is hidden (nothing to push down later)
windows.set((ws) => [...ws, { id: 'notes', app: 'notes', x: 2200, y: 300, w: 600, h: 400, desktop: 1 }]);
await flush();
wm.move('notes', 2200, 0);
await flush();
check('a floating window stays below the bar\'s place', wm.get('notes').y, 28);

// the pointer resting on the top edge of the main display brings the bar back, after the dwell
await pointer(2600, 0);
await wait(150);
check('edge: not at the Dock\'s 120 ms (the top edge has tabs and window buttons)', bars(), 1);
await wait(DWELL + 250);
check('edge: the bar comes back after the dwell', bars(), 2);
check('edge: nothing is resized by it', [areaY(M), wm.frame(wm.get('files')).y], [28, 0]);
await pointer(2600, 20);
await wait(700);
check('on the bar: it stays', bars(), 2);
await pointer(2600, 700);
await wait(800);
check('the pointer left: it goes', bars(), 1);
// the top edge of the other display does nothing to this one
await pointer(500, 0);
await wait(DWELL + 250);
check('the left display\'s edge: the main bar stays hidden', bars(), 1);

// a button down is never the dwell: a click on a tab at the edge, a drag held there
await pointer(2600, 300);
await down(2600, 300);
await pointer(2600, 0);
await wait(DWELL + 250);
check('a drag held at the edge brings nothing', bars(), 1);
await up(2600, 0);
await pointer(2700, 0);
await down(2700, 0);
await wait(60);
await up(2700, 0);
await wait(DWELL + 250);
check('a click at the edge brings nothing by itself', bars(), 1);
await pointer(2701, 0);
await wait(DWELL + 250);
check('resting there afterwards does', bars(), 2);
await pointer(2600, 700);
await wait(800);
// a press begun on the edge and pulled down (a finger on a touchscreen)
await pointer(2600, 0);
await down(2600, 0);
await pointer(2600, 10);
await wait(40);
check('a press on the edge pulled 10 px: not yet', bars(), 1);
await pointer(2600, 24);
await wait(300);
check('pulled past 16 px: the bar comes', bars(), 2);
await up(2600, 24);
await pointer(2600, 700);
await wait(800);
check('and goes when the pointer leaves', bars(), 1);

// an open menu keeps it while the pointer is elsewhere
await pointer(2600, 0);
await wait(DWELL + 250);
const logo = () => textNodes('LordOS');
await click(logo()[1]);
await pointer(2600, 700);
await wait(800);
check('a menu of it open: it stays', [bars(), textNodes('shell.menu.about').length > 0], [2, true]);
await click(logo()[1]);
await pointer(2600, 701);
await wait(800);
check('the menu closed: it goes', bars(), 1);

// any pop-up of the shell holds a bar that is in view (a status item's panel, a menu), and does not bring a hidden one
const release = holdBars();
await wait(100);
check('a pop-up open elsewhere does not bring a hidden bar', bars(), 1);
await pointer(2600, 0);
await wait(DWELL + 250);
await pointer(2600, 700);
await wait(900);
check('a pop-up open keeps a bar that is in view', bars(), 2);
release();
await wait(900);
check('the pop-up closed: it goes', bars(), 1);

// the Overview is the desktop: every bar shows, and no frame changes
overviewShowing.set(true);
await wait(300);
check('Overview: both bars, the window\'s frame unchanged', [bars(), hiddenBarIds(), wm.frame(wm.get('files')).y], [2, [], 0]);
overviewShowing.set(false);
await wait(700);
check('Overview closed: hidden again', bars(), 1);

// a window on another desktop changes nothing on this one
windows.set((ws) => ws.map((w) => (w.id === 'files' ? { ...w, desktop: 2 } : w)));
// the bar slides back over animation frames (16 ms each here): wait for it to be in view, not for a fixed 20 ms, which
// one late frame on a busy machine outran ("got [[],1], want [[],2]" in a full suite run; with 24 ms frames it failed
// every time)
for (let i = 0; i < 100 && bars() !== 2; i++) await wait(20);
check('on another desktop: the bar is back', [hiddenBarIds(), bars()], [[], 2]);
windows.set((ws) => ws.map((w) => (w.id === 'files' ? { ...w, desktop: 1 } : w)));
await wait(700);     // it slides away a moment after a window is maximized under it
check('back on this desktop: hidden again', [hiddenBarIds(), bars()], [[42], 1]);

// restored: the bar is back and no other window moved
const before = JSON.stringify(wm.get('notes'));
wm.toggleMaximize('files');
await wait(250);
check('restored: the bar is back', [hiddenBarIds(), bars(), wm.frame(wm.get('files')).y >= 28], [[], 2, true]);
check('restored: the floating window did not move', JSON.stringify(wm.get('notes')), before);

// maximized again, then minimized: the bar comes back
wm.toggleMaximize('files');
await wait(700);
check('maximized again: hidden', [hiddenBarIds(), bars()], [[42], 1]);
wm.minimize('files');
await wait(250);
check('minimized: the bar is back', [hiddenBarIds(), bars()], [[], 2]);

// Reduce motion: the bar is there at once, with no slide
windows.set((ws) => ws.map((w) => (w.id === 'files' ? { ...w, minimized: false, maximized: true } : w)));
settings.set({ reduceMotion: true });
await wait(700);
check('reduce motion: hidden', bars(), 1);
await pointer(3000, 1);
await wait(DWELL + 60);
check('reduce motion: in view right after the dwell', bars(), 2);

// the mode 'never' again: everything as before
settings.set(barHidePatch(settings.get(), 'never'));
await wait(20);
check('never again: the maximized window is below the bar', [areaY(M), wm.frame(wm.get('files')).y], [28, 28]);
check('never again: both bars in view', bars(), 2);
process.exit(0);
