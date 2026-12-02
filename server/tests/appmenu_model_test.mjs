// App menus of X11 Linux apps without a screen (sdk/appmenumodel.js): a dbusmenu layout as the menu bar's menus.
// node server/tests/appmenu_model_test.mjs
import { appMenuRows, appMenuGroups, appMenuWindowId } from '../../sdk/appmenumodel.js';

let ok = 0;
const eq = (name, a, b) => { if (JSON.stringify(a) !== JSON.stringify(b)) { console.log(`FAIL ${name}: ${JSON.stringify(a)} != ${JSON.stringify(b)}`); process.exitCode = 1; } else ok++; };

// a layout as lord-server sends it (server/src/ui/snimodel.c), VS Code's shape
const layout = [
  { id: 1, label: 'File', enabled: true, sub: [
    { id: 11, label: 'New Text File', enabled: true, hint: 'Ctrl+N' },
    { sep: true },
    { id: 12, label: 'Open Recent', enabled: true, sub: [
      { id: 121, label: '~/project', enabled: true },
      { id: 122, label: 'More', enabled: true, sub: [{ id: 1221, label: 'Deep', enabled: true }] },
    ] },
    { sep: true },
    { sep: true },
    { id: 13, label: 'Auto Save', enabled: true, toggle: 'checkmark', on: true },
    { id: 14, label: 'Revert File', enabled: false },
    { sep: true },
  ] },
  { id: 2, label: 'Edit', enabled: true, sub: [] },          // empty (not filled yet): no menu
  { id: 3, label: 'Lonely', enabled: true },                 // no submenu: no place in a bar
  { sep: true },
  { id: 4, label: 'Help', enabled: true, sub: [{ id: 41, label: 'About', enabled: true }] },
];

const picked = [];
const groups = appMenuGroups(layout, (id) => picked.push(id));
eq('menus of the bar', groups.map((g) => g.label), ['File', 'Help']);
const file = groups[0].items;
eq('rows of File', file.map((r) => (r === '-' ? '-' : r.label || r.header)), ['New Text File', '-', 'Open Recent', '-', 'Auto Save', 'Revert File']);
eq('the shortcut as the hint', file[0].hint, 'Ctrl+N');
eq('no hint without a shortcut', 'hint' in file[4], false);
eq('a check mark', file[4].checked, true);
eq('disabled', file[5].disabled, true);
eq('trailing separator dropped, runs kept as one', file.filter((r) => r === '-').length, 2);
const recent = file[2].submenu;
eq('a submenu opens beside its row', recent.map((r) => r.label || r.header), ['~/project', 'More', 'Deep']);
eq('deeper levels as a header', recent[1], { header: 'More' });

file[0].onClick();
recent[2].onClick();
groups[1].items[0].onClick();
eq('a choice gives the entry id', picked, [11, 1221, 41]);

eq('nothing', appMenuGroups(null, () => {}), []);
eq('garbage entries skipped', appMenuGroups([null, 5, 'x', { sep: true }], () => {}), []);
eq('an empty submenu row is disabled', appMenuRows([{ id: 1, label: 'X', enabled: true, sub: [] }], () => {})[0].disabled, true);
eq('window id', appMenuWindowId(7), 'linux#7');

console.log(process.exitCode ? 'app menu model: FAILED' : `app menu model: ${ok} ok`);
