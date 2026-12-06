// The tiling menu on the maximize button, as data (sdk/maximizemenumodel.js, 0.8.9.6.4).
// node server/tests/maximize_menu_model_test.mjs
import { maximizeMenuModel, maximizeMenuEntries, maximizeMenuStep, maximizeMenuPlace, canOpenByHover, MOVE_ZONES, ARRANGE_LAYOUTS, HOVER_MS, PRESS_MS, LEAVE_MS, MENU_GAP, MENU_EDGE } from '../../sdk/maximizemenumodel.js';
import { SNAP_ZONES, ARRANGE_ZONES, snapRect } from '../../sdk/snap.js';

let ok = 0;
const eq = (name, a, b) => { if (JSON.stringify(a) !== JSON.stringify(b)) { console.log(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); process.exitCode = 1; } else ok++; };
const keys = (list) => list.map((e) => e.key);

eq('about half a second to open, a moment to close', [HOVER_MS, PRESS_MS, LEAVE_MS], [500, 500, 300]);
// nothing new: every zone is one wm.snap takes, every layout one wm.arrange takes
eq('every zone offered is a snap zone', [...MOVE_ZONES.flat(), 'max'].every((z) => SNAP_ZONES.includes(z)), true);
eq('every snap zone is offered', SNAP_ZONES.every((z) => [...MOVE_ZONES.flat(), 'max'].includes(z)), true);
eq('every layout offered is one of wm.arrange\'s', ARRANGE_LAYOUTS.map(([k]) => k), Object.keys(ARRANGE_ZONES));
eq('a layout needs as many other windows as it has zones, less this one (quarters work from three)', ARRANGE_LAYOUTS.map(([k, need]) => need <= ARRANGE_ZONES[k].length - 1), [true, true, true, true, true]);
eq('the pictures come from the snap geometry', snapRect('left', { x: 0, y: 0, w: 22, h: 14 }), { x: 0, y: 0, w: 11, h: 14 });

// ---- the entries by window state ----
const plain = maximizeMenuModel({ has: true, others: 0, canFullscreen: true });
eq('Move & Resize: halves, corners, thirds', plain.move.map(keys), [['left', 'right', 'top', 'bottom'], ['top-left', 'top-right', 'bottom-left', 'bottom-right'],
  ['left-third', 'center-third', 'right-third', 'left-two-thirds', 'right-two-thirds']]);
eq('Fill & Arrange: Fill first, then the arrangements', keys(plain.fill), ['max', 'left-right', 'right-left', 'top-bottom', 'bottom-top', 'quarters']);
eq('alone on its desktop: the arrangements wait', plain.fill.map((e) => e.disabled), [false, true, true, true, true, true]);
eq('a floating window: Full Screen, no Previous Size', keys(plain.more), ['fullscreen']);
eq('one other window: the pairs', maximizeMenuModel({ others: 1 }).fill.map((e) => e.disabled), [false, false, false, false, false, true]);
eq('two others: quarters too', maximizeMenuModel({ others: 2 }).fill.map((e) => e.disabled), [false, false, false, false, false, false]);
eq('a Linux app\'s window: no Full Screen (it goes full screen by itself)', keys(maximizeMenuModel({ canFullscreen: false }).more), []);
const maxed = maximizeMenuModel({ maximized: true, canFullscreen: true });
eq('maximized: Previous Size after Full Screen', keys(maxed.more), ['fullscreen', 'restore']);
eq('maximized: Fill is where it is', maxed.fill.filter((e) => e.current).map((e) => e.key), ['max']);
const left = maximizeMenuModel({ snapped: 'left' });
eq('snapped left: Previous Size', keys(left.more), ['restore']);
eq('snapped left: Left is where it is', maximizeMenuEntries(left).filter((e) => e.current).map((e) => e.key), ['left']);
eq('a floating window is nowhere yet', maximizeMenuEntries(plain).some((e) => e.current), false);
eq('the kinds', [...new Set(maximizeMenuEntries(maxed).map((e) => e.kind))], ['zone', 'arrange', 'fullscreen', 'restore']);
eq('19 pictures and the rows', [maximizeMenuEntries(plain).length, maximizeMenuEntries(maxed).length], [20, 21]);
for (const [why, st] of [['locked', { locked: true }], ['picture-in-picture', { pip: true }], ['full screen', { fullscreen: true }], ['gone', { has: false }]]) {
  eq(`${why}: no menu`, maximizeMenuModel(st), null);
}
eq('no state at all: a plain menu', keys(maximizeMenuModel(null).fill).length, 6);
eq('no model: no entries', maximizeMenuEntries(null), []);

// ---- the keyboard ----
const e = maximizeMenuEntries(plain);                 // 13 zones, max, 5 disabled arrangements, fullscreen
eq('→ from nothing: the first', maximizeMenuStep(e, -1, 'ArrowRight'), 0);
eq('← from nothing: the last', maximizeMenuStep(e, -1, 'ArrowLeft'), 19);
eq('→ and ↓ go on, ← and ↑ back', [maximizeMenuStep(e, 0, 'ArrowRight'), maximizeMenuStep(e, 0, 'ArrowDown'), maximizeMenuStep(e, 3, 'ArrowLeft'), maximizeMenuStep(e, 3, 'ArrowUp')], [1, 1, 2, 2]);
eq('over what can\'t be chosen', [maximizeMenuStep(e, 13, 'ArrowRight'), maximizeMenuStep(e, 19, 'ArrowLeft')], [19, 13]);
eq('around the ends', [maximizeMenuStep(e, 19, 'ArrowRight'), maximizeMenuStep(e, 0, 'ArrowLeft')], [0, 19]);
eq('Home and End', [maximizeMenuStep(e, 7, 'Home'), maximizeMenuStep(e, 7, 'End')], [0, 19]);
eq('another key: where it was', maximizeMenuStep(e, 7, 'a'), 7);
eq('from a disabled entry: the next that can be chosen', [maximizeMenuStep(e, 15, 'ArrowRight'), maximizeMenuStep(e, 15, 'ArrowLeft')], [19, 13]);
eq('nothing to choose', maximizeMenuStep([{ disabled: true }], -1, 'ArrowRight'), -1);

// ---- where it goes: under the button, on the button's side (it follows Left / Right and right to left by itself) ----
const D = { x: 0, y: 0, w: 1920, h: 1080 }, S = { w: 268, h: 230 };
const L = maximizeMenuPlace({ x: 140, y: 110, w: 13, h: 13 }, S, D);
eq('buttons on the left: the panel starts by the button, under it', L, { left: 132, top: 110 + 13 + MENU_GAP, side: 'left' });
const R = maximizeMenuPlace({ x: 1700, y: 110, w: 44, h: 34 }, S, D);
eq('buttons on the right (Classic, or Flow in Arabic): it ends by the button', R, { left: 1700 + 44 + 8 - 268, top: 150, side: 'right' });
eq('...and covers the button\'s column either way', [L.left <= 140 && L.left + S.w >= 153, R.left <= 1700 && R.left + S.w >= 1744], [true, true]);
eq('at the screen\'s left edge: inside it', maximizeMenuPlace({ x: 2, y: 10, w: 13, h: 13 }, S, D).left, MENU_EDGE);
eq('at the right edge: inside it', maximizeMenuPlace({ x: 1900, y: 10, w: 18, h: 18 }, S, D).left, 1920 - 268 - MENU_EDGE);
eq('no room under the button: above it', maximizeMenuPlace({ x: 500, y: 1000, w: 20, h: 20 }, S, D).top, 1000 - MENU_GAP - 230);
eq('a second display: inside that one', maximizeMenuPlace({ x: 1925, y: 30, w: 13, h: 13 }, S, { x: 1920, y: 0, w: 1280, h: 800 }), { left: 1926, top: 49, side: 'left' });
eq('whole pixels', (() => { const p = maximizeMenuPlace({ x: 140.4, y: 110.6, w: 13.3, h: 13.3 }, S, D); return Number.isInteger(p.left) && Number.isInteger(p.top); })(), true);

// ---- may resting the pointer open it ----
eq('the switch on, nothing held: yes', canOpenByHover({ enabled: true }), true);
eq('the switch off', canOpenByHover({ enabled: false }), false);
eq('a window being moved or resized', canOpenByHover({ enabled: true, dragging: true }), false);
eq('a mouse button held', canOpenByHover({ enabled: true, buttonHeld: true }), false);
eq('a locked, picture-in-picture or full screen window', [canOpenByHover({ enabled: true, locked: true }), canOpenByHover({ enabled: true, pip: true }), canOpenByHover({ enabled: true, fullscreen: true })], [false, false, false]);
eq('nothing known', canOpenByHover(null), false);

console.log(`maximize-menu-model-test: ${ok} checks passed`);
