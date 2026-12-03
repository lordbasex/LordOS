// app_menus_model_test.mjs — an app's menus as the menu bar keeps them (sdk/appmenusmodel.js; ws216 QA, bug L): the bar is
// told only when what it draws changed, a click always runs the app's newest handler, and an isolated app's ids stay
// while its menus look the same.   node tests/app_menus_model_test.mjs   (from server/)
import { menuShape, stableMenus, appMenuPlan, appMenuWire } from '../../sdk/appmenusmodel.js';

let ok = 0, bad = 0;
const eq = (name, a, b) => { if (JSON.stringify(a) === JSON.stringify(b)) ok++; else { bad++; console.log(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); } };
const yes = (name, v) => eq(name, !!v, true);

let ran = [];
const menus = (n, extra = {}) => [
  { label: 'File', items: [{ label: 'New', hint: '❖N', onClick: () => ran.push(`new${n}`) }, '-', { label: 'Close', onClick: () => ran.push(`close${n}`), ...extra }] },
  { label: 'View', items: [{ label: 'Zoom', submenu: [{ label: 'In', onClick: () => ran.push(`in${n}`) }, '-', { label: 'Out', checked: true, onClick: () => ran.push(`out${n}`) }] }] },
];

// the shape: what is drawn, never which handler
eq('the same menus with new handlers have the same shape', menuShape(menus(1)), menuShape(menus(2)));
yes('a label changes it', menuShape(menus(1)) !== menuShape([{ label: 'Edit', items: [] }]));
yes('a disabled item changes it', menuShape(menus(1)) !== menuShape(menus(1, { disabled: true })));
yes('a mark changes it', menuShape(menus(1)) !== menuShape(menus(1, { checked: true })));
yes('an item with a handler is not one without', menuShape([{ label: 'a', items: [{ label: 'x', onClick: () => {} }] }]) !== menuShape([{ label: 'a', items: [{ label: 'x' }] }]));
const IconA = () => null, IconB = () => null;
yes('a component to draw counts by which one it is', menuShape([{ items: [{ label: 'x', Icon: IconA }] }]) !== menuShape([{ items: [{ label: 'x', Icon: IconB }] }]));
eq('the same component, the same shape', menuShape([{ items: [{ label: 'x', Icon: IconA }] }]), menuShape([{ items: [{ label: 'x', Icon: IconA }] }]));
const el1 = { $$typeof: Symbol.for('react.transitional.element'), type: 'x' }, el2 = { $$typeof: Symbol.for('react.transitional.element'), type: 'x' };
yes('an element counts by which one it is', menuShape([{ icon: el1 }]) !== menuShape([{ icon: el2 }]));

// the first time: told, with handlers that run
let r = stableMenus(undefined, menus(1));
yes('the first menus are told', r.changed && r.shown === r.rec.shown);
const shown = r.shown;
eq('what is shown reads the same', [shown[0].label, shown[0].items[0].label, shown[0].items[0].hint, shown[0].items[1], shown[1].items[0].submenu[2].checked], ['File', 'New', '❖N', '-', true]);
shown[0].items[0].onClick();
shown[1].items[0].submenu[0].onClick();
eq('a click runs the app\'s handler', ran, ['new1', 'in1']);

// given again, the same to look at: nothing is told, the same object stays, and a click runs the newest handler
ran = [];
let told = 0;
for (let n = 2; n <= 200; n++) { r = stableMenus(r.rec, menus(n)); if (r.changed) told++; }
eq('199 renders with the same menus tell the bar nothing', told, 0);
yes('the bar keeps the very same object', r.shown === shown && r.rec.shown === shown);
shown[0].items[2].onClick();
shown[1].items[0].submenu[2].onClick();
eq('a click after them runs the newest handler, not the first', ran, ['close200', 'out200']);

// a real change is told, once
r = stableMenus(r.rec, menus(201, { disabled: true }));
yes('a real change is told', r.changed && r.shown !== shown && r.shown[0].items[2].disabled === true);
const r2 = stableMenus(r.rec, menus(202, { disabled: true }));
yes('and then quiet again', !r2.changed && r2.shown === r.shown);
ran = [];
shown[0].items[0].onClick();          // the old object, still held by a menu that was open
yes('an old object\'s handler does nothing wrong', ran.length <= 1);

// no menus
eq('menus taken away are told', [stableMenus(r2.rec, null).changed, stableMenus(r2.rec, null).rec, stableMenus(r2.rec, null).shown], [true, null, null]);
eq('nothing twice is quiet', stableMenus(null, undefined).changed, false);
yes('a handler whose place is gone answers nothing', (() => { const a = stableMenus(undefined, [{ items: [{ label: 'x', onClick: () => 1 }] }]); a.rec.live = []; return a.shown[0].items[0].onClick() === undefined; })());

// the isolated app's side: slots in a fixed order, the same key for the same look, ids in their places
const p1 = appMenuPlan(menus(1)), p2 = appMenuPlan(menus(2));
eq('the same look, the same key', p1.key, p2.key);
eq('one slot per item and submenu item, in order', p1.slots.length, 5);
yes('another look, another key', appMenuPlan(menus(1, { checked: true })).key !== p1.key);
ran = [];
p2.slots[0](); p2.slots[3]();
eq('the slots hold the newest handlers', ran, ['new2', 'in2']);
const wire = appMenuWire(p1.ser, (i) => `m${i + 10}`);
eq('the wire form: ids, no slots, separators kept', [wire[0].items[0].id, wire[0].items[1], wire[0].items[2].id, wire[1].items[0].id, wire[1].items[0].submenu[0].id, wire[1].items[0].submenu[1], wire[1].items[0].submenu[2].id, 'slot' in wire[0].items[0]],
  ['m10', '-', 'm11', 'm12', 'm13', '-', 'm14', false]);
eq('an item without a handler has an empty slot', appMenuPlan([{ label: 'a', items: [{ label: 'x' }] }]).slots, [null]);
eq('no menus', [appMenuPlan(null).ser, appMenuPlan(null).slots], [[], []]);

console.log(`app-menus-model-test: ${ok} ok${bad ? `, ${bad} failed` : ''}`);
process.exit(bad ? 1 : 0);
