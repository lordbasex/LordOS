// place_model_test.mjs — a window comes back on the display it was on, or somewhere visible when that one is gone.
import assert from 'node:assert';
import { displayKey, findDisplay, placeOf, cleanPlace, restoreFrame, putPlace, MAX_PLACES, personPlacesOnly, personPlaced, normalFrame, personFrame, personMove, personMoveCounts, agentInputNow } from '../../sdk/placemodel.js';

const A = { id: 1, name: 'Dell U2415', connector: 'HDMI-A-1', x: 0, y: 0, w: 1920, h: 1080, main: true };
const B = { id: 2, name: 'LG 27', connector: 'DP-1', x: 1920, y: 0, w: 2560, h: 1440 };
const area = (d) => ({ x: d.x, y: d.y + 28, w: d.w, h: d.h - 28 });
const both = [A, B];

// known by what it is, not by its index or place in the list
const p = placeOf({ x: 2020, y: 128, w: 800, h: 600 }, B);
assert.deepEqual(p, { d: displayKey(B), x: 100, y: 128, w: 800, h: 600, max: false });
assert.equal(findDisplay(p.d, [B, A]), B);
const moved = { ...B, x: -2560, id: 9 };                       // arranged on the other side, a new id
assert.deepEqual(restoreFrame(p, [A, moved], area, { main: A }).x, -2460);
assert.equal(findDisplay(displayKey(B), [{ ...B, connector: 'DP-2' }]).connector, 'DP-2');   // same monitor, another port
assert.equal(findDisplay(displayKey(B), [{ ...B, connector: 'DP-2' }, { ...B, connector: 'DP-3' }]), null);   // two alike: can't tell
assert.equal(findDisplay(displayKey(B), [{ ...A, connector: 'DP-1' }]), null);               // another monitor on that port

// the display is gone, or the place is off the screen: a visible place on one that exists
const gone = restoreFrame(p, [A], area, { main: A });
assert.ok(gone.x >= 0 && gone.x + gone.w <= 1920 && gone.y >= 28 && gone.y + gone.h <= 1080);
const off = restoreFrame({ ...p, x: 9000, y: 9000 }, both, area, { main: A });
assert.ok(off.x + off.w <= B.x + B.w && off.y + off.h <= B.h);
const big = restoreFrame({ ...p, w: 9000, h: 9000 }, [A], area, { main: A });
assert.ok(big.w <= 1920 && big.h <= 1052);

// the Dock's assignment chooses the display; a fixed app keeps its size; a twin doesn't land on the first
assert.ok(restoreFrame(p, both, area, { main: A, assigned: A }).x < 1920);
const fx = restoreFrame({ ...p, w: 1000, h: 900, max: true }, both, area, { main: A, fixed: true, size: [400, 300] });
assert.deepEqual([fx.w, fx.h, fx.maximized], [400, 300, false]);
assert.equal(restoreFrame(p, both, area, { main: A, shift: 30 }).x, 2050);

// maximized, snapped, lifted by the keyboard and fullscreen
assert.equal(placeOf({ x: 0, y: 0, w: 900, h: 700, maximized: true }, A).max, true);
assert.equal(placeOf({ x: 0, y: 0, w: 960, h: 1080, snapped: 'left', restore: { x: 50, y: 60, w: 500, h: 400 } }, A).w, 500);
assert.equal(placeOf({ x: 0, y: 0, w: 960, h: 300, oskFrame: { x: 5, y: 6, w: 500, h: 700, maximized: true } }, A).h, 700);
assert.equal(placeOf({ x: 0, y: 0, w: 960, h: 300, fullscreen: true }, A), null);
assert.equal(placeOf({ x: 0, y: 0, w: 200, h: 100, pip: {} }, A), null);

// settings are data: nothing odd gets through
for (const v of [null, 'x', {}, { d: 'a', x: 'y', y: 0, w: 100, h: 100 }, { d: 'a', x: 0, y: 0, w: 1, h: 100 }, { d: 'a', x: 0, y: 0, w: 1e9, h: 100 }]) assert.equal(cleanPlace(v), null);
assert.equal(restoreFrame({ d: 'a' }, both, area, { main: A }), null);

let all = {};
for (let i = 0; i < MAX_PLACES + 5; i++) all = putPlace(all, `a${i}`, p);
assert.equal(Object.keys(all).length, MAX_PLACES);
assert.ok(!all.a0 && all[`a${MAX_PLACES + 4}`]);
// Android apps (app id waydroid.<package>): a place is theirs only once the person moved or resized the window
assert.equal(personPlacesOnly('linux:waydroid.org.fdroid.fdroid'), true);
assert.equal(personPlacesOnly('desktop:waydroid.org.fdroid.fdroid'), true);
assert.equal(personPlacesOnly('desktop:WayDroid.app#main'), true);
for (const k of ['linux:firefox', 'desktop:org.gnome.Nautilus', 'linux:waydroid', 'waydroid.x', 'linux:xwaydroid.x', '', null, 3]) assert.equal(personPlacesOnly(k), false, String(k));
const opened = { x: 180, y: 36, w: 921, h: 576 };
assert.equal(personPlaced({ ...opened }, opened), false, 'where LordOS put it');
assert.equal(personPlaced({ ...opened, x: 181 }, opened), false, 'a pixel of rounding');
assert.equal(personPlaced({ ...opened, x: 300 }, opened), true, 'moved');
assert.equal(personPlaced({ ...opened, w: 700 }, opened), true, 'resized');
assert.equal(personPlaced({ ...opened, maximized: true }, opened), false, 'maximized only: the frame it comes back to is still LordOS\'s');
assert.equal(personPlaced({ x: 0, y: 28, w: 640, h: 610, snapped: 'left', restore: { ...opened } }, opened), false, 'snapped: its normal frame');
assert.equal(personPlaced({ x: 0, y: 28, w: 640, h: 610, snapped: 'left', restore: { ...opened, y: 90 } }, opened), true);
assert.equal(personPlaced({ ...opened }, null), false, 'nothing noted: never taken for the person');
assert.equal(personPlaced(null, opened), false);
assert.deepEqual(normalFrame({ x: 1, y: 2, w: 3, h: 4, oskFrame: { x: 5 } }), { x: 5 });
// a move counts only when the person made it (windows.js onPersonMove): what is saved is the frame at that moment
// (personFrame), so a tiler or the theme moving the window later, or before any person's move, saves nothing
const tiled = { x: 640, y: 28, w: 640, h: 610 };                 // a tiler put the window in a slot: no person's move
assert.equal(personPlaced(personFrame(undefined), opened), false, 'no person move, whatever the tiler did');
const dragged = personFrame({ ...opened, x: 300, y: 90 });
assert.deepEqual(dragged, { x: 300, y: 90, w: 921, h: 576, maximized: false });
assert.equal(personPlaced(dragged, opened), true, 'the person dragged it');
assert.equal(personPlaced(personFrame({ ...opened, x: 181 }), opened), false, 'a drag that ended where it began');
assert.deepEqual(personFrame({ ...tiled, snapped: 'right', restore: { ...dragged } }), { ...dragged, maximized: false }, 'snapped by Super+arrow: its normal frame');
assert.equal(personFrame({ ...opened, maximized: true }).maximized, true);
assert.equal(personFrame({ x: NaN, y: 0, w: 1, h: 1 }), null);
assert.equal(personFrame(null), null);
// ws239 e2e: Android answers the person's resize (hook N2) with a buffer of that size a moment later, noted as the app's
// own frame before the save: the person's move is decided at the move, against the frame the window had right before it
{
  const resized = { ...opened, w: 700, h: 450 };
  const m = personMove(resized, opened);
  assert.deepEqual(m, { x: 180, y: 36, w: 700, h: 450, maximized: false, auto: opened });
  assert.equal(personMoveCounts(m), true, 'resized by the person');
  assert.equal(personPlaced(m, resized), false, 'compared at the save with Android\'s echo it looked like LordOS\'s (the bug)');
  assert.equal(personMoveCounts(personMove({ ...opened }, opened)), false, 'a grab that changed nothing');
  assert.equal(personMoveCounts(personMove(resized, null)), false, 'nothing noted before it: never taken for the person');
  assert.equal(personMoveCounts(personMove(resized, { x: NaN, y: 0, w: 1, h: 1 })), false);
  assert.equal(personMove(null, opened), null);
  assert.equal(personMoveCounts(null), false);
  assert.equal(personMove({ ...resized, snapped: 'left', restore: { ...resized } }, opened).w, 700, 'its normal frame');
}
// an AI agent's drag is never the person's (windows.js personMoved)
assert.equal(agentInputNow({ hands: { injecting: () => true } }), true);
assert.equal(agentInputNow({ hands: { injecting: () => false } }), false);
assert.equal(agentInputNow({ hands: { injecting: () => 1 } }), false, 'only true');
assert.equal(agentInputNow({ hands: { injecting: () => { throw new Error('refused'); } } }), false);
assert.equal(agentInputNow({}), false, 'no Hands');
assert.equal(agentInputNow(null), false);
// the mark survives a settings round trip; anything but true is no mark
assert.equal(cleanPlace({ ...p, person: true }).person, true);
assert.equal('person' in cleanPlace({ ...p, person: 'yes' }), false);
assert.equal('person' in cleanPlace(p), false);
console.log('place-model-test: ok');
