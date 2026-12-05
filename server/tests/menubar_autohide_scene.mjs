// menubar_autohide_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): Flow's menu bar hidden over a
// maximized window (Settings → Desktop & Dock → Menu Bar → "Hide the menu bar when a window is maximized",
// menuBar.autohide). Two monitors side by side over the stub `lord` (the bundle's banner); <MenuBars> from
// themes/default/components/MenuBar.jsx and the real SDK's window store, with a work area function built like Flow's
// (themes/default/index.jsx areaFn, without the Dock: it can't be imported without starting the shell). It checks that
// nothing changes with the switch off, that a maximized window takes its display's bar height (and only there, and only
// on the desktop in view), that the desktop widgets' steady area keeps it, that the pointer at the top edge brings the
// bar back and that it goes when the pointer leaves, that an open menu keeps it, and that restoring or minimizing the
// window gives the bar its place back. Prints one line per check: "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { settings } from '../../sdk/settings.js';
import { windows, activeDesktop, configureWindows, workAreaOf, wm, keepWindowsInWorkAreas } from '../../sdk/windows.js';
import { MenuBars } from '../../themes/default/components/MenuBar.jsx';
import { makeTheme } from '../../themes/default/tokens.js';
import { ThemeProvider, useStore, menuBarPrefs, menuBarPatch, menuBarEveryDisplay, barReserved, hiddenBars } from '../../sdk/index.js';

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

// Flow's work area without the Dock (themes/default/index.jsx workAreaFor / areaFn)
const MENU_H = 28;
const barHide = (s, o) => (menuBarPrefs(s).autohide && !(o && o.steady) ? { windows: windows.get(), active: activeDesktop.get(), displays: rt.displays() } : null);
configureWindows({ apps: [], workArea: (d, o) => {
  const s = settings.get();
  const bar = barReserved(d, menuBarEveryDisplay(s), rt.screen.mirror, barHide(s, o)) ? MENU_H : 0;
  return { x: d.x, y: d.y + bar, w: d.w, h: d.h - bar };
} });
const areaY = (d, o) => workAreaOf(d, o).y;

enableShellLayers();
const t = makeTheme({ mode: 'dark', accent: 'azul', effects: true });
function Scene() {
  const list = useStore(windows), active = useStore(activeDesktop), s = useStore(settings);
  const all = rt.displays();
  const hidden = hiddenBars(all, true, false, menuBarPrefs(s).autohide ? { windows: list, active, displays: all } : null).join(',');
  return h(ThemeProvider, { tokens: t },
    h(MenuBars, { t, height: MENU_H, displays: all, every: true, mirror: false, hidden, focused: null, focusRect: null,
      control: null, clock: null, unread: false, onClock: () => {}, onControlCenter: () => {}, onLaunchpad: () => {} }));
}
rt.render(h(Scene));
await flush();
const bars = () => textNodes('⌕').length;

// a window maximized on the main display, the switch off: as before
windows.set([{ id: 'files', app: 'files', x: 2100, y: 200, w: 900, h: 600, desktop: 1, maximized: true }]);
await flush();
check('off: the main display keeps the bar\'s height', areaY(M), 28);
check('off: the maximized window starts below the bar', wm.frame(wm.get('files')).y, 28);
check('off: both bars drawn', bars(), 2);

// the switch on: the maximized window takes the main display's bar height; the left display keeps its bar
settings.set(menuBarPatch(settings.get(), 'autohide', true));
await wait(20);
check('on: the main display\'s work area starts at its top', [areaY(M), workAreaOf(M).h], [0, 1440]);
check('on: the maximized window covers the top', wm.frame(wm.get('files')), { x: 1920, y: 0, w: 2560, h: 1440 });
check('on: the left display, with no maximized window, keeps its bar', areaY(L), 28);
check('on: the desktop widgets\' steady area keeps the bar', areaY(M, { steady: true }), 28);
check('on: the main display\'s bar is not drawn', bars(), 1);

// the pointer at the top edge of the main display brings it back over the window; leaving it, it goes
await pointer(2600, 0);
await wait(60);
check('edge: not yet (it waits a moment)', bars(), 1);
await wait(300);
check('edge: the bar comes back', bars(), 2);
check('edge: the work area doesn\'t change with it', areaY(M), 0);
await pointer(2600, 20);
await wait(700);
check('on the bar: it stays', bars(), 2);
await pointer(2600, 700);
await wait(800);
check('the pointer left: it goes', bars(), 1);
// the top edge of the other display does nothing to this one
await pointer(500, 0);
await wait(300);
check('the left display\'s edge: the main bar stays hidden', bars(), 1);

// an open menu keeps it while the pointer is elsewhere
await pointer(2600, 0);
await wait(300);
const logo = () => textNodes('LordOS');
await click(logo()[1]);
await pointer(2600, 700);
await wait(800);
check('a menu of it open: it stays', [bars(), textNodes('shell.menu.about').length > 0], [2, true]);
await click(logo()[1]);
await pointer(2600, 701);
await wait(800);
check('the menu closed: it goes', bars(), 1);

// a window on another desktop changes nothing on this one
windows.set((ws) => ws.map((w) => (w.id === 'files' ? { ...w, desktop: 2 } : w)));
await wait(20);
check('on another desktop: the bar is back', [areaY(M), bars()], [28, 2]);
windows.set((ws) => ws.map((w) => (w.id === 'files' ? { ...w, desktop: 1 } : w)));
await wait(700);     // it slides away a moment after a window is maximized under it
check('back on this desktop: hidden again', [areaY(M), bars()], [0, 1]);

// a floating window dragged to the very top while the bar is hidden, then the maximized one restored
windows.set((ws) => [...ws, { id: 'notes', app: 'notes', x: 2200, y: 0, w: 600, h: 400, desktop: 1 }]);
await flush();
check('a floating window may sit at the top over the maximized one', wm.get('notes').y, 0);
wm.toggleMaximize('files');
await wait(250);
check('restored: the bar\'s place and the bar are back', [areaY(M), bars()], [28, 2]);
keepWindowsInWorkAreas();     // what Flow's desktop does when a bar comes back (themes/default/index.jsx)
check('restored: the floating window moves below the bar', wm.get('notes').y, 28);

// maximized again, then minimized: the bar comes back
wm.toggleMaximize('files');
await wait(700);
check('maximized again: hidden', [areaY(M), bars()], [0, 1]);
wm.minimize('files');
await wait(250);
check('minimized: the bar is back', [areaY(M), bars()], [28, 2]);

// Reduce motion: the bar is there at once, with no slide
wm.toggleMaximize('files');
windows.set((ws) => ws.map((w) => (w.id === 'files' ? { ...w, minimized: false, maximized: true } : w)));
settings.set({ reduceMotion: true });
await wait(700);
check('reduce motion: hidden', bars(), 1);
await pointer(3000, 1);
await wait(150);
const strip = parents.get(parents.get(parents.get(textNodes('⌕')[1] || 0)));
check('reduce motion: shown in place right after the wait', [bars(), (styles.get(strip) || {}).top], [2, 0]);

// the switch off again: everything as before
settings.set(menuBarPatch(settings.get(), 'autohide', false));
await wait(20);
check('off again: the bar\'s height is reserved', [areaY(M), wm.frame(wm.get('files')).y], [28, 28]);
check('off again: both bars drawn', bars(), 2);
process.exit(0);
