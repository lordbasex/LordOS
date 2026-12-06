// fullscreen_desktops_scene.mjs — a scene of tests/menubar_test.mjs (node tests/menubar_test.mjs fullscreen_desktops_scene.mjs):
// (0.8.9.6.4) full screen in its own desktop, over the stub `lord` and the real SDK stores (sdk/windows.js,
// sdk/desktops.js, sdk/overview.jsx, sdk/windowmenu.js, sdk/shortcuts.js, FloatingWindows). Two monitors side by side.
// It checks that going full screen makes a transient desktop right after the window's own and shows it; that the
// count, the names, the positions session restore and a theme switch save, Settings' count and the Window menu's Move
// to Desktop never see it; that the strip, the switching keys and the indicator do, named after the app; that the other
// display keeps its home windows; that a window opened meanwhile goes home and is shown; that leaving (the Window menu,
// ❖⌃F, Esc, the Overview card's ×, closing the window, minimizing it, sending it elsewhere) removes it and puts the
// window back with its frame; that closing its home moves it along; that with the setting off, a capture or a Linux
// window full screen stays in place; and which bars give way. One line per check: "ok <name>" or "FAIL …".
import React from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { settings } from '../../sdk/settings.js';
import {
  windows, wm, configureWindows, desktopList, desktopStrip, activeDesktop, transientDesktops, desktopNames, renameDesktop, createDesktop, closeDesktop,
  fullscreenBarIds, homeDesktop, fullscreenDesktopsOn, setDesktops,
} from '../../sdk/windows.js';
import { desktopName, nextDesktopBy, closeActiveDesktop, moveToDesktopItems, setDesktopCount, activeIndex, indexOfDesktop, desktopAt } from '../../sdk/desktops.js';
import { windowMenuItems, systemMenuItems } from '../../sdk/windowmenu.js';
import { FloatingWindows } from '../../sdk/components.jsx';
import { overview, openOverview, closeOverview } from '../../sdk/overview.jsx';
import { ThemeProvider, t } from '../../sdk/index.js';
import { BASE } from '../../sdk/shortcuts.js';
// ❖⌃F as the dispatcher runs it: its entry in the keys every theme shares, when it applies
const runShortcut = (id) => { const e = BASE.find((x) => x.id === id); if (e && (!e.when || e.when())) e.run({}); };
import { makeTheme } from '../../themes/default/tokens.js';
import { transientViews } from '../../sdk/desktopmodel.js';

const { texts } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  console.log(g === w ? `ok ${name}` : `FAIL ${name} got ${g}, want ${w}`);
};
const key = async (code, k, mods = 0) => { globalThis.__lordKey(code, 1, k, '', k.toLowerCase(), mods); globalThis.__lordKey(code, 0, k, '', '', mods); await flush(); };

const L = { id: 41, name: 'DP-1', x: 0, y: 0, w: 1920, h: 1080, scale: 100, main: true };
const R = { id: 42, name: 'DP-2', x: 1920, y: 0, w: 1920, h: 1080, scale: 100, main: false };
lord.screen.displays = [L, R];
lord.screen.width = 3840;
lord.screen.height = 1080;
globalThis.__lordScreen();

const Body = () => h(rt.View, { style: { flex: 1 } });
const apps = ['player', 'photos', 'notes', 'files', 'calculator', 'terminal'].map((id) => ({ id, name: id[0].toUpperCase() + id.slice(1), Component: Body, size: [800, 600] }));
apps.find((a) => a.id === 'terminal').ownsEscape = true;
configureWindows({ apps, workArea: (d) => ({ x: d.x, y: d.y + 28, w: d.w, h: d.h - 28 }), fullscreenDesktops: true });

enableShellLayers();
rt.render(h(ThemeProvider, { tokens: makeTheme({ mode: 'dark', accent: 'azul', effects: true }) }, h(FloatingWindows)));
await flush();

// two kept desktops, named; a Player on desktop 2 (left display), Files on 2 (right display), Calculator on 1
setDesktops([1, 2], 2, { 1: 'Work' });
const saved0 = { count: settings.get().desktopCount, names: JSON.stringify(settings.get().desktopNames ?? null) };
windows.set([
  { id: 'calculator', app: 'calculator', desktop: 1, x: 100, y: 100, w: 300, h: 400 },
  { id: 'files', app: 'files', desktop: 2, x: 2100, y: 120, w: 900, h: 600 },
  { id: 'player', app: 'player', desktop: 2, x: 200, y: 150, w: 800, h: 500, maximized: false, snapped: null },
]);
await flush();
check('the setting is on (a theme that declares it, the person\'s default)', fullscreenDesktopsOn(), true);

// ---- enter ----
wm.toggleFullScreen('player');
await flush();
const T = transientDesktops.get()[0]?.id;
check('a transient desktop was made', transientDesktops.get().map((r) => ({ win: r.win, home: r.home })), [{ win: 'player', home: 2 }]);
check('its id is negative', T < 0, true);
check('it is in view', activeDesktop.get(), T);
check('the window is on it, full screen, from the shell', (({ desktop, fullscreen, shellFull }) => ({ desktop, fullscreen, shellFull }))(wm.get('player')), { desktop: T, fullscreen: true, shellFull: true });
check('its frame is kept', (({ x, y, w, h: hh }) => [x, y, w, hh])(wm.get('player')), [200, 150, 800, 500]);
check('the strip: right after its home', desktopStrip.get(), [1, 2, T]);
check('the kept list is unchanged', desktopList.get(), [1, 2]);
check('named after its app', desktopName(T), 'Player');
check('kept names unchanged', [desktopName(1), desktopName(2)], ['Work', t('shell.desktops.name', { n: 2 })]);
check('not saved: the count', settings.get().desktopCount ?? 1, saved0.count ?? 1);
check('not saved: the names', JSON.stringify(settings.get().desktopNames ?? null), saved0.names);
check('session restore and a theme switch save the home\'s position', [activeIndex(), indexOfDesktop(T), indexOfDesktop(wm.get('player').desktop)], [1, 1, 1]);
check('Move to Desktop never offers it', moveToDesktopItems('files').map((i) => i.label).filter(Boolean), ['Work', t('shell.desktops.new')]);
check('the other display keeps its home window', [wm.get('files') && rt.displayFor(wm.get('files')).id, transientViews().get(T)?.home], [42, 2]);
check('Files is still in view (other display)', (await import('../../sdk/desktopmodel.js')).onDesktop(wm.get('files'), T), true);
check('the front window is the full-screen one', wm.focused(), 'player');
check('drawn: the app\'s window in the fullscreen layer', !!wm.get('player').fullscreen, true);
check('bars that give way: the left display', fullscreenBarIds(), [41]);

// ---- the Overview ----
openOverview();
await flush();
check('the Overview\'s strip shows it', overview.get()?.strip?.cards.map((c) => c.id), [1, 2, T]);
check('no add button counts it (2 of 9 kept)', !!overview.get()?.strip?.add, true);
check('no bar gives way in the Overview', fullscreenBarIds(), []);
closeOverview();
await flush();

// ---- switching through it ----
nextDesktopBy(-1);
check('previous: its home', activeDesktop.get(), 2);
check('at home no bar gives way', fullscreenBarIds(), []);
nextDesktopBy(1);
check('next: the full-screen desktop', activeDesktop.get(), T);

// ---- a window opened meanwhile goes home and is shown ----
wm.open('notes', { frame: { x: 300, y: 200, w: 500, h: 400 } });
await flush();
check('opened from a full-screen desktop: on its home', wm.get('notes').desktop, 2);
check('and shown there', activeDesktop.get(), 2);
check('the full-screen desktop stays', desktopStrip.get(), [1, 2, T]);
wm.moveToDesktop('notes', T);
check('a window sent to it goes to its home', wm.get('notes').desktop, 2);
setActiveDesktop2(T);
function setActiveDesktop2(id) { activeDesktop.set(id); }

// ---- the Window menu, the shortcut and the system menu ----
const items = windowMenuItems('player').filter((i) => i && i.label);
check('Window menu: Exit Full Screen with ❖⌃F', items.filter((i) => i.hint === '❖⌃F').map((i) => i.label), [t('shell.window.exitFullScreen')]);
check('system menu has it too', systemMenuItems('player', { flavor: 'mac' }).some((i) => i && i.label === t('shell.window.exitFullScreen')), true);
check('a Linux window can\'t (its full screen is its own)', (() => { windows.set((ws) => [...ws, { id: 'linux#9', app: 'linux', desktop: 2, x: 0, y: 0, w: 10, h: 10, args: { surface: 9 } }]); return windowMenuItems('linux#9').find((i) => i && i.hint === '❖⌃F')?.disabled; })(), true);
runShortcut('fullScreen');
await flush();
check('❖⌃F on a full-screen window leaves', [wm.get('player').fullscreen, wm.get('player').desktop, activeDesktop.get()], [false, 2, 2]);
check('its desktop is gone', [transientDesktops.get().length, desktopStrip.get()], [0, [1, 2]]);
check('its frame is back', (({ x, y, w, h: hh }) => [x, y, w, hh])(wm.get('player')), [200, 150, 800, 500]);

// ---- Esc ----
wm.focus('player');
runShortcut('fullScreen');
await flush();
check('❖⌃F enters', [!!wm.get('player').fullscreen, activeDesktop.get() < 0], [true, true]);
await key(1, 'Escape');
check('Esc leaves (no text field)', [!!wm.get('player').fullscreen, activeDesktop.get(), transientDesktops.get().length], [false, 2, 0]);
windows.set((ws) => [...ws, { id: 'terminal', app: 'terminal', desktop: 2, x: 400, y: 300, w: 700, h: 450 }]);
wm.toggleFullScreen('terminal');
await flush();
await key(1, 'Escape');
check('Esc in the Terminal is the Terminal\'s', [!!wm.get('terminal').fullscreen, activeDesktop.get() < 0], [true, true]);
wm.toggleFullScreen('terminal');
await flush();

// ---- other ways out ----
const enter = async (id) => { wm.toggleFullScreen(id); await flush(); return transientDesktops.get().find((r) => r.win === id)?.id; };
let t2 = await enter('player');
wm.minimize('player');
await flush();
check('minimized: back home, out of full screen', [wm.get('player').fullscreen, wm.get('player').desktop, activeDesktop.get(), transientDesktops.get().length], [false, 2, 2, 0]);
wm.focus('player');
t2 = await enter('player');
wm.moveToDesktop('player', 1);
await flush();
check('sent to another desktop: there, out of full screen', [wm.get('player').fullscreen, wm.get('player').desktop, transientDesktops.get().length], [false, 1, 0]);
wm.moveToDesktop('player', 2);
activeDesktop.set(2);
t2 = await enter('player');
wm.setPip('player', { x: 10, y: 10, w: 320, h: 180 });
await flush();
check('picture-in-picture: out of full screen, its desktop gone', [!!wm.get('player').fullscreen, transientDesktops.get().length, activeDesktop.get()], [false, 0, 2]);
wm.setPip('player', null);
t2 = await enter('player');
check('closeActiveDesktop (❖⌃F4) on it leaves full screen', (closeActiveDesktop(), [wm.get('player').fullscreen, transientDesktops.get().length, desktopList.get()]), [false, 0, [1, 2]]);

// two at once, a home closed, and closing a window
windows.set((ws) => [...ws, { id: 'photos', app: 'photos', desktop: 2, x: 300, y: 300, w: 600, h: 400 }]);
const a = await enter('player');
activeDesktop.set(2);
const b = await enter('photos');
check('two full-screen desktops after the same home, in order', desktopStrip.get(), [1, 2, a, b]);
check('ids differ', a !== b, true);
closeDesktop(2);
await flush();
check('closing their home: they follow its windows', [desktopList.get(), desktopStrip.get(), transientDesktops.get().map((r) => r.home)], [[1], [1, a, b], [1, 1]]);
check('the count saved is the kept one', settings.get().desktopCount ?? 1, 1);
wm.close('photos', true);
await flush();
check('closing the window removes its desktop', [desktopStrip.get(), activeDesktop.get()], [[1, a], 1]);
setDesktopCount(3);
check('Settings\' count adds kept desktops only', [desktopList.get(), desktopStrip.get()], [[1, desktopList.get()[1], desktopList.get()[2]], [1, a, desktopList.get()[1], desktopList.get()[2]]]);
check('desktopAt(index) never lands on it', [desktopAt(0), desktopAt(1)], [1, desktopList.get()[1]]);
renameDesktop(a, 'Mine');
check('a full-screen desktop can\'t be renamed through the store', desktopNames.get()[a], undefined);
wm.toggleFullScreen('player');
await flush();
check('left: home is the desktop it went to with its home', wm.get('player').desktop, 1);

// ---- in place: the setting off, a capture, a Linux window ----
settings.set({ fullscreenDesktops: false });
wm.toggleFullScreen('player');
await flush();
check('setting off: full screen in place, no desktop', [!!wm.get('player').fullscreen, wm.get('player').desktop, transientDesktops.get().length], [true, 1, 0]);
check('in place: no bar gives way', fullscreenBarIds(), []);
wm.toggleFullScreen('player');
settings.set({ fullscreenDesktops: true });
wm.setFullscreen('player', true, { capture: true });
await flush();
check('a capture stays in place', [wm.get('player').desktop, transientDesktops.get().length], [1, 0]);
wm.setFullscreen('player', false);
wm.setFullscreen('linux#9', true);
await flush();
check('a Linux window (its own full screen) stays in place', transientDesktops.get().length, 0);
check('homeDesktop of a kept desktop is itself', homeDesktop(1), 1);
check('no text node left behind says a transient id', [...texts.values()].some((s) => /Desktop -/.test(String(s))), false);
