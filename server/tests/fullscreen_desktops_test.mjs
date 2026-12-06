// fullscreen_desktops_test.mjs — (0.8.9.6.4) full screen in its own desktop, the pure rules (sdk/desktopmodel.js
// "transient desktops", sdk/menubarmodel.js fullscreenBars): the ids, the strip's order, what is counted and saved by
// position (never a transient desktop), what the other displays show while one is in view, which bars give way and
// when Esc leaves full screen. The runtime half (sdk/windows.js, sdk/desktops.js, the Overview, Settings' count,
// session restore and a theme switch) is tests/fullscreen_desktops_scene.mjs.
//
//   node tests/fullscreen_desktops_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const M = await import(path.join(here, '../../sdk/desktopmodel.js'));
const B = await import(path.join(here, '../../sdk/menubarmodel.js'));
const {
  isTransient, nextTransientId, homeOf, stripOrder, keptOf, keptIndex, rehome, keptSlot, setTransientViews, onDesktop, visibleOn, focusedOn,
  keyboardWindow, surfaceState, mountedOn, windowHidden, neighbor, namesByPosition, cleanCount, escapeLeavesFullScreen, MAX_TRANSIENT, MAX_DESKTOPS,
} = M;

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const a = JSON.stringify(got), b = JSON.stringify(want);
  if (a !== b) { bad++; console.error(`FAIL ${name}: ${a} != ${b}`); }
};
const ids = (l) => l.map((w) => w.id);

// ---- ids ----
eq('kept ids are not transient', [1, 2, 9, 0].map(isTransient), [false, false, false, false]);
eq('negative integers are', [-1, -7].map(isTransient), [true, true]);
eq('junk is not', [-1.5, '-1', null, undefined, NaN].map(isTransient), [false, false, false, false, false]);
eq('first transient id', nextTransientId([]), -1);
eq('below every one in use', nextTransientId([{ id: -1 }, { id: -3 }]), -4);
eq('never meets a kept id', nextTransientId(null), -1);
eq('at most', [MAX_TRANSIENT, MAX_DESKTOPS], [9, 9]);

// ---- the strip ----
const R = [{ id: -1, win: 'player', home: 2 }, { id: -2, win: 'photos', home: 2 }, { id: -3, win: 'notes', home: 1 }];
eq('no transients: the list itself', stripOrder([1, 2, 3], []), [1, 2, 3]);
eq('each right after its home, in the order made', stripOrder([1, 2, 3], R), [1, -3, 2, -1, -2, 3]);
eq('reordering the kept ones carries them', stripOrder([3, 2, 1], R), [3, 2, -1, -2, 1, -3]);
eq('a home that is gone: at the end', stripOrder([1, 3], [{ id: -1, win: 'x', home: 2 }]), [1, 3, -1]);
eq('kept of a strip', keptOf([1, -3, 2, -1, -2, 3]), [1, 2, 3]);
eq('home of a transient', homeOf(R, -2), 2);
eq('home of a kept desktop is itself', homeOf(R, 3), 3);
eq('home of an unknown transient: itself', homeOf(R, -9), -9);

// ---- what is counted, named and saved by position: never a transient desktop ----
eq('position of a kept desktop', keptIndex([1, 2, 3], R, 3), 2);
eq('position of a transient: its home\'s (session restore, theme switch)', keptIndex([1, 2, 3], R, -1), 1);
eq('the count is the kept list\'s', cleanCount(keptOf(stripOrder([1, 2], R)).length), 2);
eq('names by position: the kept list only', namesByPosition([1, 2], { 1: 'Work', 2: 'Play', [-1]: 'Player' }), ['Work', 'Play']);
eq('closing a home moves its transients with its windows', rehome(R, 2, 3), [{ id: -1, win: 'player', home: 3 }, { id: -2, win: 'photos', home: 3 }, R[2]]);
// dragging a kept desktop in the strip: the slot is the strip's, the position kept is among the kept
eq('drag 3 to the front of the strip', keptSlot([1, -3, 2, -1, -2, 3], 3, 0), 0);
eq('drag 1 past 2\'s transients', keptSlot([1, -3, 2, -1, -2, 3], 1, 4), 1);
eq('drag 1 to the end', keptSlot([1, -3, 2, -1, -2, 3], 1, 5), 2);

// ---- switching: transient desktops are steps of the strip like the others ----
const strip = stripOrder([1, 2, 3], [R[0]]);
eq('next from the home is its full-screen desktop', neighbor(strip, 2, 1), -1);
eq('next from it is the following kept one', neighbor(strip, -1, 1), 3);
eq('previous from it is its home', neighbor(strip, -1, -1), 2);

// ---- what shows while a transient desktop is in view: its window on its display, the home desktop elsewhere ----
const LEFT = { x: 0, y: 0, w: 1920, h: 1080 }, RIGHT = { x: 1920, y: 0, w: 2560, h: 1440 };
const list = [
  { id: 'files', desktop: 2, x: 100, y: 100, w: 800, h: 600 },                    // home, on the left display
  { id: 'notes', desktop: 2, x: 2200, y: 200, w: 700, h: 500 },                   // home, on the right display
  { id: 'calc', desktop: 3, x: 2000, y: 100, w: 300, h: 400 },                    // another desktop
  { id: 'linux#7', desktop: 2, x: 300, y: 300, w: 600, h: 400, args: { surface: 7 } },   // a Linux window at home, left
  { id: 'player', desktop: -1, x: 2100, y: 150, w: 900, h: 600, fullscreen: true }, // full screen on the right
];
setTransientViews(new Map([[-1, { home: 2, rect: RIGHT }]]));
eq('the full-screen window is on its desktop', onDesktop(list[4], -1), true);
eq('home windows on the other display stay in view', [onDesktop(list[0], -1), onDesktop(list[3], -1)], [true, true]);
eq('a home window on the full-screen display is out of sight', onDesktop(list[1], -1), false);
eq('another desktop\'s window never shows', onDesktop(list[2], -1), false);
eq('visible (framed) on the transient desktop: the left display\'s home windows', ids(visibleOn(list, -1)), ['files', 'linux#7']);
eq('the front window is the full-screen one (raised when it went full screen)', focusedOn(list, -1)?.id, 'player');
eq('it has the keyboard', keyboardWindow(list, -1, false), 'player');
eq('a click on the left display\'s window can take it', focusedOn([...list.slice(0, 4).filter((w) => w.id !== 'files'), list[4], list[0]], -1)?.id, 'files');
eq('a Linux window there is not parked', surfaceState(list[3], -1).parked, false);
eq('mounted: the Linux window stays', ids(mountedOn(list, -1)).includes('linux#7'), true);
eq('the hidden home window keeps its state (mounted, hidden)', [ids(mountedOn(list, -1)).includes('notes'), windowHidden(list[1], -1)], [true, true]);
eq('at home, the full-screen window is out of sight', onDesktop(list[4], 2), false);
eq('at home, everything of home shows', ids(visibleOn(list, 2)), ['files', 'notes', 'linux#7']);
eq('a view for another transient changes nothing here', onDesktop(list[0], -5), false);
setTransientViews(new Map([[-1, { home: 2, rect: LEFT }]]));
eq('full screen on the left: the right display keeps home', [onDesktop(list[0], -1), onDesktop(list[1], -1)], [false, true]);
setTransientViews(new Map([[-1, { home: 2, rect: null }]]));
eq('no display known: nothing else shows', onDesktop(list[0], -1), false);
setTransientViews(null);
eq('no views: only its own window', [onDesktop(list[0], -1), onDesktop(list[4], -1)], [false, true]);

// ---- which bars give way: the full-screen display's, while its desktop is in view ----
const D = [{ id: 41, ...LEFT }, { id: 42, ...RIGHT }];
const rec = [{ id: -1, win: 'player', home: 2 }];
eq('bars: the full-screen display', B.fullscreenBars(D, list, -1, rec), [42]);
eq('bars: none at home', B.fullscreenBars(D, list, 2, rec), []);
eq('bars: none in the Overview', B.fullscreenBars(D, list, -1, rec, true), []);
eq('bars: none for a minimized window', B.fullscreenBars(D, list.map((w) => (w.id === 'player' ? { ...w, minimized: true } : w)), -1, rec), []);
eq('bars: none once it left full screen', B.fullscreenBars(D, list.map((w) => (w.id === 'player' ? { ...w, fullscreen: false } : w)), -1, rec), []);
eq('bars: none without records', B.fullscreenBars(D, list, -1, null), []);
eq('bars: full screen in place (no record) gives no bar away', B.fullscreenBars(D, [{ id: 'p', desktop: 2, fullscreen: true, x: 0, y: 0, w: 10, h: 10 }], 2, []), []);

// ---- Esc ----
const fs = { id: 'player', fullscreen: true };
eq('Esc leaves full screen', escapeLeavesFullScreen(fs, { id: 'player' }, false), true);
eq('not while a text field has the keys', escapeLeavesFullScreen(fs, {}, true), false);
eq('not for a capture (its own Esc)', escapeLeavesFullScreen({ ...fs, capture: true }, {}, false), false);
eq('not in an app that keeps Esc (the Terminal)', escapeLeavesFullScreen(fs, { ownsEscape: true }, false), false);
eq('not for a window that is not full screen', escapeLeavesFullScreen({ id: 'x' }, {}, false), false);
eq('nothing for no window', escapeLeavesFullScreen(null, {}, false), false);

console.log(bad ? `fullscreen-desktops-test: ${n - bad}/${n} ok, ${bad} FAILED` : `fullscreen-desktops-test: ${n}/${n} ok`);
process.exit(bad ? 1 : 0);
