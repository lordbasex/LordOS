// trash_menu_model_test.mjs — the Trash's quick menu (GitHub #303, sdk/trashmenumodel.js): Files' sidebar Trash and
// the Dock's or taskbar's Trash. Empty Trash… is the person's own (final), off when empty; Put Back All too; the dim
// line says how much it holds once counted.
import assert from 'node:assert';
import { trashMenuItems, trashInfoLine } from '../../sdk/trashmenumodel.js';

const t = (k, v) => (k === 'files.items' ? `${v.count} item${v.count === 1 ? '' : 's'}` : k);
const bytes = (n) => `${n} B`;
const fn = () => {};
const labels = (items) => items.map((x) => (x === '-' ? '-' : x.label));

// Files' sidebar: everything, counted
let items = trashMenuItems({ t, full: true, info: { count: 3, size: 120 }, formatBytes: bytes, open: fn, openNew: fn, empty: fn, restoreAll: fn, settings: fn });
assert.deepEqual(labels(items), ['shell.dock.open', 'files.menu.openTab', '-', 'files.trash.emptyAsk', 'files.trash.restoreAll', '-', '3 items · 120 B', 'files.trash.settings']);
const empty = items.find((x) => x.label === 'files.trash.emptyAsk');
assert.equal(empty.final, true, 'an agent never presses Empty Trash');
assert.ok(empty.destructive && empty.danger && !empty.disabled);
assert.equal(empty.onClick, fn, 'the caller\'s own action, which asks first');
const line = items.find((x) => x.info);
assert.ok(line.disabled && !line.onClick, 'the count is a dim line, not an action');

// empty: nothing to empty or put back
items = trashMenuItems({ t, full: false, info: { count: 0, size: 0 }, formatBytes: bytes, open: fn, openNew: fn, empty: fn, restoreAll: fn, settings: fn });
assert.ok(items.find((x) => x.label === 'files.trash.emptyAsk').disabled);
assert.ok(items.find((x) => x.label === 'files.trash.restoreAll').disabled);
assert.equal(items.find((x) => x.info).label, 'files.trash.isEmpty');

// not counted yet: no line, and Empty waits for whether it is full
items = trashMenuItems({ t, full: false, info: null, open: fn, empty: fn });
assert.deepEqual(labels(items), ['shell.dock.open', '-', 'files.trash.emptyAsk', '-', 'files.trash.isEmpty']);
items = trashMenuItems({ t, full: true, info: null, open: fn, empty: fn });
assert.deepEqual(labels(items), ['shell.dock.open', '-', 'files.trash.emptyAsk'], 'full but not counted: no line yet, no stray separator');
// Empty without an action is off (a theme that can't confirm doesn't offer it)
assert.ok(trashMenuItems({ t, full: true, info: null, open: fn }).find((x) => x.label === 'files.trash.emptyAsk').disabled);
// the Dock names its own "new window"
items = trashMenuItems({ t, full: true, info: { count: 1, size: 5 }, formatBytes: bytes, open: fn, openNew: fn, openNewLabel: 'New Window', empty: fn });
assert.equal(items[1].label, 'New Window');
assert.equal(items.find((x) => x.info).label, '1 item · 5 B');

// the line alone
assert.equal(trashInfoLine({ count: 2, size: null }, true, t, bytes), '2 items', 'no size when du could not tell');
assert.equal(trashInfoLine({ count: 0, size: 0 }, true, t, bytes), null, 'only a disk\'s trash holds something: not "empty"');
assert.equal(trashInfoLine(null, false, t, bytes), 'files.trash.isEmpty');
assert.equal(trashInfoLine({ count: 4, size: 9 }, true, t, null), '4 items');
console.log('trash-menu-model-test: ok');
