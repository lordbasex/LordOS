// fullscreen_linux_scene.mjs — a scene of tests/menubar_test.mjs (node tests/menubar_test.mjs fullscreen_linux_scene.mjs):
// (0.8.10, phase C) a Linux window's own full screen in a desktop of its own, over the stub `lord` and the real SDK
// (sdk/wayland.js's events, sdk/windows.js). A recording lord.wayland stands for lord-server. It checks that lord-server's
// "fullscreen" gives the window a transient desktop after its own, in view, and that lord-server is told
// (fullscreenDesktop) without ever parking the window on the way; that "unfullscreen" with away (parked on a desktop not in
// view, under the Overview) keeps that desktop and a plain one (the app left full screen) removes it, the window back
// home; that the Overview parks it and opens; that the card's × asks lord-server to end its full screen; that the
// bars give way on its display; that with the setting off nothing changes; and (maintainer's report on ws229) that a
// click into a window on the other display always reaches lord-server, also after lord-server gave the keys back to the
// full-screen window by itself (a press on it, "pressed", or none the shell heard of). One line per check: "ok <name>" or "FAIL …".
import { settings } from '../../sdk/settings.js';
import { windows, wm, configureWindows, desktopList, desktopStrip, activeDesktop, transientDesktops, fullscreenBarIds, setDesktops, overviewShowing } from '../../sdk/windows.js';
import { desktopName, nextDesktopBy, indexOfDesktop } from '../../sdk/desktops.js';
import '../../sdk/wayland.js';
import { openOverview, closeOverview, overview } from '../../sdk/overview.jsx';

const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  console.log(g === w ? `ok ${name}` : `FAIL ${name} got ${g}, want ${w}`);
};

const L = { id: 41, name: 'DP-1', x: 0, y: 0, w: 1920, h: 1080, scale: 100, main: true };
const R = { id: 42, name: 'DP-2', x: 1920, y: 0, w: 1920, h: 1080, scale: 100, main: false };
lord.screen.displays = [L, R];
lord.screen.width = 3840;
lord.screen.height = 1080;
globalThis.__lordScreen();

// lord-server as the SDK sees it: what it is told, in order
const told = [];
let presenting = false;
lord.wayland = new Proxy({
  state: (s, max, fs, iconic, parked) => { told.push(`state:${s}:${parked ? 'parked' : 'shown'}`); },
  focus: (s) => { told.push(`focus:${s}`); }, workAreas: () => {},
  fullscreen: () => presenting,
  fullscreenDesktop: (s, on) => { told.push(`own:${s}:${on ? 1 : 0}`); },
  exitFullscreen: (s) => { told.push(`exit:${s}`); },
}, { get: (o, k) => (k in o ? o[k] : () => undefined) });
const ev = async (sid, type, d) => { globalThis.__lordWayland(sid, type, d); await flush(); };

configureWindows({ apps: [], workArea: (d) => ({ x: d.x, y: d.y + 28, w: d.w, h: d.h - 28 }), fullscreenDesktops: true });
setDesktops([1, 2], 2, {});
// a Chromium window on desktop 2, left display, and Files (LordOS) on desktop 2, right display
await ev(7, 'map', { title: 'Example — Chromium', appId: 'chromium', width: 1000, height: 700, csd: true });
const id = windows.get().find((w) => w.args?.surface === 7)?.id;
check('the Linux window is there, on desktop 2', [!!id, wm.get(id)?.desktop], [true, 2]);
wm.setFrame(id, { x: 200, y: 100, w: 1000, h: 700 });
windows.set((ws) => [...ws, { id: 'files', app: 'files', desktop: 2, x: 2100, y: 120, w: 900, h: 600 }]);
await flush();

// F11: lord-server shows it full screen on the left display
told.length = 0;
presenting = true;
await ev(7, 'fullscreen', { x: 0, y: 0, w: 1920, h: 1080 });
const T = transientDesktops.get()[0]?.id;
check('a desktop of its own, linux, after its home', [T < 0, transientDesktops.get()[0]?.linux, desktopStrip.get()], [true, true, [1, 2, T]]);
check('in view, the window on it', [activeDesktop.get(), wm.get(id).desktop], [T, T]);
check('lord-server is told it owns a desktop', told.includes('own:7:1'), true);
check('the window was never parked on the way (no full screen lost and given back)', told.filter((x) => x === 'state:7:parked'), []);
check('the kept list is unchanged', desktopList.get(), [1, 2]);
check('named after the app', !!desktopName(T) && !/^shell\./.test(desktopName(T)), true);
check('saved as its home\'s position', indexOfDesktop(T), 1);
check('the bars give way on the left display', fullscreenBarIds(), [41]);
check('Files on the other display stays in view', (await import('../../sdk/desktopmodel.js')).onDesktop(wm.get('files'), T), true);

// switching away parks it: lord-server leaves its full screen "away", and the desktop stays
told.length = 0;
nextDesktopBy(-1);
await flush();
check('home in view', activeDesktop.get(), 2);
check('the window is parked there (lord-server keeps its full screen waiting)', told.includes('state:7:parked'), true);
await ev(7, 'unfullscreen', { away: true });
check('away: its desktop stays', [transientDesktops.get().length, wm.get(id).desktop, wm.get(id).args.fsAway], [1, T, true]);
check('no bar gives way at home', fullscreenBarIds(), []);
told.length = 0;
nextDesktopBy(1);
await flush();
check('back to it: shown again', [activeDesktop.get(), told.includes('state:7:shown')], [T, true]);
await ev(7, 'fullscreen', { x: 0, y: 0, w: 1920, h: 1080 });
check('full screen again on the same desktop', [transientDesktops.get().length, wm.get(id).args.fsAway, wm.get(id).desktop], [1, false, T]);

// the Overview: it opens over it and puts the window aside meanwhile
told.length = 0;
openOverview();
await flush();
check('the Overview opens on a full-screen desktop of its own', [overviewShowing.get(), !!overview.get()], [true, true]);
check('the window is put aside meanwhile', told.includes('state:7:parked'), true);
await ev(7, 'unfullscreen', { away: true });
check('its desktop stays under the Overview', transientDesktops.get().length, 1);
check('the strip has it', overview.get()?.strip?.cards.map((c) => c.id), [1, 2, T]);
told.length = 0;
closeOverview();
await flush();
check('closing the Overview shows it again', told.includes('state:7:shown'), true);
await ev(7, 'fullscreen', { x: 0, y: 0, w: 1920, h: 1080 });

// the app leaves full screen itself (F11 again): the desktop goes, the window is back home
told.length = 0;
await ev(7, 'unfullscreen', {});
check('the app left: its desktop is gone', [transientDesktops.get().length, desktopStrip.get()], [0, [1, 2]]);
check('the window is home, home in view', [wm.get(id).desktop, activeDesktop.get()], [2, 2]);
check('lord-server is told it no longer owns one', told.includes('own:7:0'), true);
check('its frame is its own', (({ x, y, w, h }) => [x, y, w, h])(wm.get(id)), [200, 100, 1000, 700]);

// the Overview card's ×: LordOS asks lord-server to end its full screen
await ev(7, 'fullscreen', { x: 0, y: 0, w: 1920, h: 1080 });
const T2 = transientDesktops.get()[0]?.id;
told.length = 0;
wm.setFullscreen(id, false);
await flush();
check('×: lord-server is asked to end it', told.includes('exit:7'), true);
check('×: the desktop goes at once', [transientDesktops.get().length, activeDesktop.get(), wm.get(id).desktop], [0, 2, 2]);
await ev(7, 'unfullscreen', {});
check('its unfullscreen after that changes nothing', [transientDesktops.get().length, wm.get(id).desktop], [0, 2]);
check('ids are not reused while one lives (fresh each time)', T2 < 0, true);

// minimized while full screen: the desktop goes (it comes back full screen with a new one when restored)
await ev(7, 'fullscreen', { x: 0, y: 0, w: 1920, h: 1080 });
wm.minimize(id);
await flush();
check('minimized: its desktop is gone, the window home', [transientDesktops.get().length, wm.get(id).desktop], [0, 2]);
await ev(7, 'unfullscreen', { away: true });
check('its away unfullscreen keeps nothing', transientDesktops.get().length, 0);
wm.focus(id);
await flush();
await ev(7, 'fullscreen', { x: 0, y: 0, w: 1920, h: 1080 });
check('restored, full screen again: a new desktop', transientDesktops.get().length, 1);
await ev(7, 'unfullscreen', {});

// the setting off: in place, nothing told
settings.set({ fullscreenDesktops: false });
told.length = 0;
await ev(7, 'fullscreen', { x: 0, y: 0, w: 1920, h: 1080 });
check('setting off: in place', [transientDesktops.get().length, wm.get(id).desktop, told.filter((x) => x.startsWith('own:'))], [0, 2, []]);
await ev(7, 'unfullscreen', {});
settings.set({ fullscreenDesktops: true });

// closed while full screen: the desktop goes
await ev(7, 'fullscreen', { x: 0, y: 0, w: 1920, h: 1080 });
await ev(7, 'unmap', {});
wm.close(id, true);
await flush();
check('closed: its desktop is gone', [transientDesktops.get().length, desktopStrip.get(), activeDesktop.get()], [0, [1, 2], 2]);

// (ws229) a video full screen on the left display, a terminal on the right one. lord-server moves the keys by itself on a
// press on the video (wl.c fs_pressed): the shell hears "pressed" and brings the video forward; and when it hears nothing
// (lord-server took them back at a key), a click into the terminal still tells lord-server, though the terminal was
// already in front here
await ev(9, 'map', { title: 'Terminal', appId: 'org.gnome.Console', width: 700, height: 500, csd: true });
const term = windows.get().find((w) => w.args?.surface === 9)?.id;
wm.setFrame(term, { x: 2100, y: 150, w: 700, h: 500 });
await ev(8, 'map', { title: 'YouTube — Chromium', appId: 'chromium', width: 1000, height: 700, csd: true });
const yt = windows.get().find((w) => w.args?.surface === 8)?.id;
wm.setFrame(yt, { x: 200, y: 100, w: 1000, h: 700 });
await flush();
await ev(8, 'fullscreen', { x: 0, y: 0, w: 1920, h: 1080 });
check('the video is full screen in a desktop of its own, the terminal in view beside it',
  [activeDesktop.get() < 0, (await import('../../sdk/desktopmodel.js')).onDesktop(wm.get(term), activeDesktop.get())], [true, true]);
told.length = 0;
wm.focus(term);
await flush();
check('a click into the terminal gives it the keys', told.filter((x) => x.startsWith('focus:')), ['focus:9']);
told.length = 0;
await ev(8, 'pressed', {});
check('a press on the video (lord-server\'s "pressed"): the video comes forward and the shell agrees it has the keys',
  [wm.focused() === yt, told.filter((x) => x.startsWith('focus:'))], [true, ['focus:8']]);
told.length = 0;
wm.focus(term);
await flush();
check('a click into the terminal again: lord-server is told', told.filter((x) => x.startsWith('focus:')), ['focus:9']);
told.length = 0;
wm.focus(term);
await flush();
check('the terminal already in front: lord-server is told again (it may have given the keys back to the video), once',
  told.filter((x) => x.startsWith('focus:')), ['focus:9']);
await ev(8, 'unfullscreen', {});
await ev(8, 'unmap', {});
wm.close(yt, true);
await ev(9, 'unmap', {});
wm.close(term, true);
await flush();
