// display_layout_test.mjs — Settings → Displays' arrangement math (sdk/displaylayout.js): numbering,
// the magnetic snap while dragging, the drop that always touches and never overlaps, and the scales offered.
//
//   node tests/display_layout_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const { displayNumbers, snapDisplay, resolveDrop, placementOk, touches, scaleChoices, scaleTiles, scaleValid, loginScaleState, displayCanTurnOff, confirmWith, confirmWithout } = await import(path.join(here, '../../sdk/displaylayout.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};
const ok = (name, v) => eq(name, !!v, true);
const overlap = (a, b) => a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;

// ---- scales (issue #47: up to 300 %) ----
eq('scales: 1080p offers 75, 80 and 100–200 (GitHub #158)', scaleChoices(1920, 1080), [75, 80, 100, 125, 150, 175, 200]);
eq('scales: 4K offers up to 300 (1280 × 720 logical)', scaleChoices(3840, 2160), [100, 125, 150, 175, 200, 225, 250, 275, 300]);
eq('scales: 2560 × 1600 stops at 250 (1024 × 640)', scaleChoices(2560, 1600), [100, 125, 150, 175, 200, 225, 250]);
eq('scales: rotated 4K (2160 × 3840) stops at 200', scaleChoices(2160, 3840), [100, 125, 150, 175, 200]);
eq('scales: a tiny panel still gets 100–200, and 75 and 80', scaleChoices(800, 480), [75, 80, 100, 125, 150, 175, 200]);
eq('tiles: 100–200 shows every step, and 75 before them', scaleTiles(scaleChoices(1920, 1080), 100, 100), [75, 100, 125, 150, 175, 200]);
eq('tiles: 100–300 shows every other step', scaleTiles(scaleChoices(3840, 2160), 200, 200), [100, 150, 200, 250, 300]);
eq('tiles: the current one replaces the nearest pick', scaleTiles(scaleChoices(3840, 2160), 275, 200), [100, 150, 200, 275, 300]);
eq('tiles: current and recommended both kept', scaleTiles(scaleChoices(3840, 2160), 175, 225), [100, 175, 225, 250, 300]);
eq('tiles: 100–250 has seven choices, five tiles', scaleTiles(scaleChoices(2560, 1600), 100, 175), [100, 150, 175, 225, 250]);
eq('tiles: a saved 300 on a 1080p panel is shown', scaleTiles(scaleChoices(1920, 1080), 300, 100), [75, 100, 125, 175, 200, 300]);
eq('tiles: an invalid value is ignored', scaleTiles(scaleChoices(1920, 1080), 133, 100), [75, 100, 125, 150, 175, 200]);
// below 100 % (GitHub #158): only 75 and 80, while the desktop stays within 2560 × 1600 logical
eq('scales: a MacBook 1280 × 800 offers 75–200', scaleChoices(1280, 800), [75, 80, 100, 125, 150, 175, 200]);
eq('scales: 1440p gets none below 100 (3413 logical)', scaleChoices(2560, 1440), [100, 125, 150, 175, 200, 225]);
eq('scales: 4K gets none below 100', scaleChoices(3840, 2160)[0], 100);
eq('scales: a rotated 1080p (1080 × 1920) is offered them too', scaleChoices(1080, 1920).slice(0, 3), [75, 80, 100]);
eq('scales: 1920 × 1200 at 80 is 2400 × 1500, at 75 2560 × 1600', scaleChoices(1920, 1200).slice(0, 2), [75, 80]);
eq('tiles: the current 80 is the small tile', scaleTiles(scaleChoices(1280, 800), 80, 100), [80, 100, 125, 150, 175, 200]);
eq('tiles: a saved 75 on 1440p is still shown', scaleTiles(scaleChoices(2560, 1440), 75, 100), [75, 100, 125, 175, 200, 225]);
eq('tiles: 4K keeps its five', scaleTiles(scaleChoices(3840, 2160), 200, 200), [100, 150, 200, 250, 300]);
eq('valid: 75, 80, 100, 300', [75, 80, 100, 300].map(scaleValid), [true, true, true, true]);
eq('valid: not 50, 70, 90, 133, 325', [50, 70, 90, 133, 325, '75'].map(scaleValid), [false, false, false, false, false, false]);

// ---- numbers ----
eq('numbers: main first, then list order', displayNumbers([
  { id: 40, active: true, w: 1280 }, { id: 41, active: true, w: 1920, main: true }, { id: 42, active: false }, { id: 43, active: true, w: 800 },
]), { 41: 1, 40: 2, 43: 3 });
eq('numbers: one display', displayNumbers([{ id: 7, active: true, w: 1280, main: true }]), { 7: 1 });
eq('numbers: nothing', displayNumbers(null), {});

// ---- touching ----
const A = { x: 0, y: 0, w: 1280, h: 800 };
ok('side by side touches', touches(A, { x: 1280, y: 0, w: 100, h: 100 }));
ok('stacked touches', touches(A, { x: 100, y: 800, w: 100, h: 100 }));
eq('a corner alone does not touch', touches(A, { x: 1280, y: 800, w: 100, h: 100 }), false);
eq('a gap does not touch', touches(A, { x: 1281, y: 0, w: 100, h: 100 }), false);

// ---- snapping while dragging (threshold 120 logical px ≈ 12 preview px at k = 0.1) ----
const two = [A, { x: 1280, y: 0, w: 1920, h: 1080 }];
const T = 120;
eq('near the right edge, slightly low: edge to edge, tops aligned', snapDisplay(two, 1, 1330, 60, T), { x: 1280, y: 0 });
eq('bottoms aligned when closer than tops', snapDisplay(two, 1, 1300, -250, T), { x: 1280, y: -280 });
eq('centers aligned', snapDisplay(two, 1, 1290, -130, T), { x: 1280, y: -140 });
eq('left of it', snapDisplay(two, 1, -1900, 10, T), { x: -1920, y: 0 });
eq('below it, lefts aligned', snapDisplay(two, 1, 50, 850, T), { x: 0, y: 800 });
eq('below it, centered', snapDisplay(two, 1, -300, 820, T), { x: -320, y: 800 });
eq('far away: no snap', snapDisplay(two, 1, 3000, 3000, T), { x: 3000, y: 3000 });
eq('far below: x does not stick to its side', snapDisplay(two, 1, 1300, 2000, T), { x: 1300, y: 2000 });

// ---- drop: always touching, never overlapping ----
const valid = (rects, i, p) => placementOk(rects, i, p.x, p.y);
eq('valid snapped drop is kept', resolveDrop(two, 1, 1330, 60, T), { x: 1280, y: 0 });
const p1 = resolveDrop(two, 1, 400, 200, T);                  // dropped on top of the main display
ok('dropped on top: valid', valid(two, 1, p1));
const p2 = resolveDrop(two, 1, 4000, 3000, T);                // dropped in empty space
ok('dropped far away: valid', valid(two, 1, p2));
eq('dropped far away: lands at the nearest corner region', p2, { x: 1280, y: 799 });
const p3 = resolveDrop(two, 1, 1280, 900, 0);                 // corner-only touch, no snapping
ok('corner only: slides to share an edge', valid(two, 1, p3));
eq('diagonal offset allowed while edges touch', resolveDrop(two, 1, 1280, 500, 0), { x: 1280, y: 500 });
// three displays in a row: dropping the third into the middle one slides it out
const three = [A, { x: 1280, y: 0, w: 1920, h: 1080 }, { x: 3200, y: 0, w: 1024, h: 768 }];
const p4 = resolveDrop(three, 2, 1500, 100, T);
ok('three: valid', valid(three, 2, p4));
for (let j = 0; j < 2; j++) eq(`three: no overlap with ${j}`, overlap({ ...p4, w: 1024, h: 768 }, three[j]), false);
// stacked under the main one, centered
eq('stacked, centered', resolveDrop(two, 1, -310, 805, T), { x: -320, y: 800 });

// a sweep: every drop over a grid is valid, for 2 and 3 displays and both thresholds
let sweepBad = 0;
for (const [rects, i] of [[two, 1], [two, 0], [three, 2], [three, 1], [three, 0]]) {
  for (let x = -5000; x <= 6000; x += 173) {
    for (let y = -3000; y <= 3000; y += 157) {
      for (const th of [0, T]) {
        const p = resolveDrop(rects, i, x, y, th);
        if (!valid(rects, i, p) || !Number.isInteger(p.x) || !Number.isInteger(p.y)) sweepBad++;
      }
    }
  }
}
eq('sweep: every drop touches and never overlaps', sweepBad, 0);

// #242: the login screen's scale switch
const cur = { connector: 'eDP-1', scale: 125 };
eq('#242 nothing chosen: off', loginScaleState(null, cur, true), { on: false, other: null, can: true });
eq('#242 this display at this scale: on', loginScaleState({ connector: 'eDP-1', scale: 125 }, cur, true), { on: true, other: null, can: true });
eq('#242 another scale: off, said', loginScaleState({ connector: 'eDP-1', scale: 150 }, cur, true), { on: false, other: { connector: 'eDP-1', scale: 150 }, can: true });
eq('#242 another display: off, said', loginScaleState({ connector: 'HDMI-A-1', scale: 100 }, cur, true).other, { connector: 'HDMI-A-1', scale: 100 });
eq('#242 not an administrator: can\'t', loginScaleState({ connector: 'eDP-1', scale: 125 }, cur, false), { on: true, other: null, can: false });
eq('#242 a value that isn\'t valid is ignored', [loginScaleState({ connector: 'eDP-1', scale: 126 }, cur, true).other, loginScaleState({ connector: 'e"DP', scale: 125 }, cur, true).other,
  loginScaleState({ connector: 7, scale: 125 }, cur, true).other], [null, null, null]);
eq('#242 no display or a scale that isn\'t valid: can\'t', [loginScaleState(null, null, true).can, loginScaleState(null, { connector: 'DP-1', scale: 101 }, true).can], [false, false]);

// #406: turning a display off, and what the 15 seconds ask about
const outsOn = [{ id: 1, active: true }, { id: 2, active: true }, { id: 3, active: false, off: true }];
eq('#406 one of two on can be turned off', [displayCanTurnOff(outsOn, 1), displayCanTurnOff(outsOn, 2)], [true, true]);
eq('#406 one already off, or not there, can\'t', [displayCanTurnOff(outsOn, 3), displayCanTurnOff(outsOn, 9), displayCanTurnOff(null, 1)], [false, false, false]);
eq('#406 the only one on can\'t', displayCanTurnOff([{ id: 1, active: true }, { id: 3, active: false }], 1), false);
const mode1 = { conn: 1, w: 1920 }, mode2 = { conn: 1, w: 1280 };
let ask = confirmWith(null, { conn: 2, off: 2 });
eq('#406 turned off: it alone comes back', ask, { conn: 2, old: null, off: [2] });
ask = confirmWith({ ...ask, left: 9 }, { conn: 1, old: mode1 });
eq('#406 a mode changed meanwhile: both come back', ask, { conn: 1, old: mode1, off: [2] });
eq('#406 a second mode: the first is the one to go back to', confirmWith(ask, { conn: 1, old: mode2 }), { conn: 1, old: mode1, off: [2] });
eq('#406 the same display twice is once', confirmWith(ask, { conn: 2, off: 2 }).off, [2]);
eq('#406 turned on by hand: the mode is still asked about', confirmWithout(ask, 2), { conn: 1, old: mode1, off: [] });
eq('#406 and nothing is asked when nothing is left', [confirmWithout({ conn: 2, old: null, off: [2] }, 2), confirmWithout(null, 2)], [null, null]);

console.log(`display-layout: ${n - bad}/${n} checks passed`);
process.exit(bad ? 1 : 0);
