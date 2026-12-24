// desk_icons_model_test.mjs — the desktop icons' model (sdk/deskiconsmodel.js): the grid per size and work area, the
// flow in left to right and right to left, obstacles, Keep Arranged's order, the manual arrangement (saved cells kept,
// a shrunk grid shown-but-not-saved, back when the room returns), the overflow tile, several displays, the keyboard,
// .desktop matching, names made safe to show, XDG_DESKTOP_DIR and the folder's rules, the launcher list and the caps.
import {
  ICON_SIZES, deskGridOf, cellRect, cellAtPoint, nearestCellToPoint, blockedCells, freeCells, nearestFreeCell, layoutIcons,
  sortItems, cleanCells, withCells, renamedCells, forgetCells, packedMoves, dropMoves, assignDisplays, keyTarget, rangeKeys,
  typeAheadTarget, cleanLaunchers, addLauncher, removeLaunchers, pruneLaunchers, desktopFileApp, displayName, nameIsOdd,
  renameTarget, stemRange, parseDesktopDir, desktopDirState, cleanDeskPrefs, deskPrefsFor, deskPrefsPatch, cleanThemeDeskIcons,
  stepSize, deskDisplayKey, placeKey, appKey, isFileKey, MAX_LAUNCHERS, MAX_POSITIONS, LAUNCHER_GRACE_MS, MARGIN,
  dropTargetOf, dropIntoOf, deskDropAction, crossMoves, movedAcross, linuxDropDir, isDeskCallback, sameDeskProps,
} from '../../sdk/deskiconsmodel.js';
import { parseDockId, dockId } from '../../sdk/dockmodel.js';
import { cleanThemeMeta } from '../../sdk/thememeta.js';

let ok = 0, bad = 0;
const eq = (label, got, want) => {
  if (JSON.stringify(got) === JSON.stringify(want)) ok++;
  else { bad++; console.log(`FAIL ${label}: ${JSON.stringify(got)} != ${JSON.stringify(want)}`); }
};

// ---- the grid ----
const area = { x: 0, y: 30, w: 1920, h: 1000 };
const g = deskGridOf(area, 'm');
eq('medium cols', g.cols, Math.floor((1920 - 2 * MARGIN) / 92));
eq('medium rows', g.rows, Math.floor((1000 - 2 * MARGIN) / 96));
eq('small grid is denser', deskGridOf(area, 's').cols > g.cols, true);
eq('xl grid is sparser', deskGridOf(area, 'xl').rows < g.rows, true);
eq('unknown size is medium', deskGridOf(area, 'huge').cw, ICON_SIZES.m.cellW);
eq('no room: empty grid', deskGridOf({ x: 0, y: 0, w: 50, h: 50 }, 'm').cols, 0);
eq('LTR first cell at the left', cellRect(g, 0, 0), { x: MARGIN, y: 30 + MARGIN, w: 92, h: 96 });
const gr = deskGridOf(area, 'm', true);
eq('RTL first cell at the right', cellRect(gr, 0, 0), { x: 1920 - MARGIN - 92, y: 30 + MARGIN, w: 92, h: 96 });
eq('RTL second column further left', cellRect(gr, 1, 0).x, 1920 - MARGIN - 2 * 92);
eq('cell at point LTR', cellAtPoint(g, MARGIN + 92 + 5, 30 + MARGIN + 100), { col: 1, row: 1 });
eq('cell at point RTL mirrors', cellAtPoint(gr, 1920 - MARGIN - 92 - 5, 30 + MARGIN + 5), { col: 1, row: 0 });
eq('cell at point outside', cellAtPoint(g, 2, 2), null);
eq('nearest cell clamps', nearestCellToPoint(g, 5000, 5000), { col: g.cols - 1, row: g.rows - 1 });
eq('step size up', stepSize('m', 1), 'l');
eq('step size stops at xl', stepSize('xl', 1), 'xl');
eq('step size stops at s', stepSize('s', -1), 's');
eq('display key by connector', deskDisplayKey({ id: 3, connector: 'DP-2' }), 'DP-2');
eq('display key without connector', deskDisplayKey({ id: 3 }), '#3');
eq('keys never collide', [isFileKey('a.txt'), isFileKey(placeKey('home')), isFileKey(appKey('desktop:firefox-esr'))], [true, false, false]);

// ---- obstacles ----
const small = deskGridOf({ x: 0, y: 0, w: 2 * MARGIN + 3 * 92, h: 2 * MARGIN + 3 * 96 }, 'm');     // 3 × 3
eq('3x3', [small.cols, small.rows], [3, 3]);
const widget = { x: MARGIN + 92 + 10, y: MARGIN + 10, w: 50, h: 50 };                                  // cell (1,0)
eq('widget blocks its cell', [...blockedCells(small, [widget])], ['1,0']);
eq('free cells flow around it', freeCells(small, blockedCells(small, [widget])).slice(0, 4), [{ col: 0, row: 0 }, { col: 0, row: 1 }, { col: 0, row: 2 }, { col: 1, row: 1 }]);
eq('a wide obstacle blocks several', blockedCells(small, [{ x: 0, y: 0, w: 2 * MARGIN + 3 * 92, h: 20 }]).size, 3);
eq('empty obstacles ignored', blockedCells(small, [null, { x: 0, y: 0, w: 0, h: 9 }]).size, 0);

// ---- Keep Arranged ----
const files = [
  { key: 'b.txt', name: 'b.txt', mtime: 3, size: 10 },
  { key: 'Zeta', name: 'Zeta', dir: true, mtime: 1 },
  { key: 'a.png', name: 'a.png', mtime: 9, size: 500 },
  { key: 'alpha', name: 'alpha', dir: true, mtime: 2 },
];
eq('folders first, then by name', sortItems(files).map((x) => x.key), ['alpha', 'Zeta', 'a.png', 'b.txt']);
eq('by kind', sortItems(files, 'kind').map((x) => x.key), ['alpha', 'Zeta', 'a.png', 'b.txt']);
eq('by date: newest first', sortItems(files, 'date').map((x) => x.key), ['alpha', 'Zeta', 'a.png', 'b.txt']);
eq('by size: largest first', sortItems(files, 'size').map((x) => x.key), ['alpha', 'Zeta', 'a.png', 'b.txt']);
eq('kind groups extensions', sortItems([{ key: 'x.txt', name: 'x.txt' }, { key: 'y.png', name: 'y.png' }, { key: 'a.txt', name: 'a.txt' }], 'kind').map((x) => x.key), ['y.png', 'a.txt', 'x.txt']);
const home = { key: placeKey('home'), label: 'Home', fixed: true };
let L = layoutIcons({ items: [...files, home], grid: small });
eq('places first, then sorted, column-major', L.placed.map((p) => [p.key, p.col, p.row]),
  [[placeKey('home'), 0, 0], ['alpha', 0, 1], ['Zeta', 0, 2], ['a.png', 1, 0], ['b.txt', 1, 1]]);
eq('no tile when all fit', L.more, null);
eq('flow order', L.order, [placeKey('home'), 'alpha', 'Zeta', 'a.png', 'b.txt']);
L = layoutIcons({ items: files, grid: small, obstacles: [widget] });
eq('keep arranged flows around a widget', L.placed.map((p) => [p.key, p.col, p.row]), [['alpha', 0, 0], ['Zeta', 0, 1], ['a.png', 0, 2], ['b.txt', 1, 1]]);
const RL = layoutIcons({ items: files, grid: deskGridOf({ x: 0, y: 0, w: 2 * MARGIN + 3 * 92, h: 2 * MARGIN + 3 * 96 }, 'm', true) });
eq('RTL: same logical cells', RL.placed.map((p) => [p.key, p.col, p.row]), [['alpha', 0, 0], ['Zeta', 0, 1], ['a.png', 0, 2], ['b.txt', 1, 0]]);
eq('RTL: first column on the right', RL.placed[0].x, MARGIN + 2 * 92);

// ---- overflow ----
const many = Array.from({ length: 12 }, (_, i) => ({ key: `f${String(i).padStart(2, '0')}`, name: `f${String(i).padStart(2, '0')}` }));
L = layoutIcons({ items: many, grid: small });
eq('9 cells: 8 icons and the tile', L.placed.length, 8);
eq('tile counts the rest', L.more.count, 4);
eq('tile on the last cell', [L.more.col, L.more.row], [2, 2]);
L = layoutIcons({ items: many.slice(0, 9), grid: small });
eq('exactly 9: no tile', [L.placed.length, L.more], [9, null]);
L = layoutIcons({ items: many, grid: small, obstacles: [widget] });
eq('tile with an obstacle: 7 + tile', [L.placed.length, L.more.count], [7, 5]);
L = layoutIcons({ items: many, grid: deskGridOf({ x: 0, y: 0, w: 10, h: 10 }) });
eq('no room at all', [L.placed.length, L.more], [0, null]);

// ---- manual arrangement ----
const saved = { 'a.png': [2, 2, 5], 'b.txt': [0, 0, 6] };
L = layoutIcons({ items: files, grid: small, arrange: 'manual', saved });
const at = (key) => { const p = L.placed.find((x) => x.key === key); return p ? [p.col, p.row, p.saved] : null; };
eq('manual: saved cells kept', [at('a.png'), at('b.txt')], [[2, 2, true], [0, 0, true]]);
eq('manual: new ones on the first free cells', [at('Zeta'), at('alpha')], [[0, 1, false], [0, 2, false]]);
// the grid shrinks to 2×2: a.png's saved cell is gone, it is shown on the nearest free cell, its saved cell unchanged
const two = deskGridOf({ x: 0, y: 0, w: 2 * MARGIN + 2 * 92, h: 2 * MARGIN + 2 * 96 }, 'm');
L = layoutIcons({ items: files.slice(0, 3), grid: two, arrange: 'manual', saved });
eq('shrunk: shown elsewhere, not saved', at('a.png'), [1, 1, false]);
eq('shrunk: the saved cell stays', saved['a.png'], [2, 2, 5]);
L = layoutIcons({ items: files.slice(0, 3), grid: small, arrange: 'manual', saved });
eq('room back: home again', at('a.png'), [2, 2, true]);
// two icons saved on the same cell: the one saved first keeps it
L = layoutIcons({ items: [{ key: 'x' }, { key: 'y' }], grid: small, arrange: 'manual', saved: { x: [1, 1, 9], y: [1, 1, 3] } });
eq('clash: earliest stamp wins', [at('y'), at('x')[2]], [[1, 1, true], false]);
// a widget dropped over a saved icon: the widget wins, the icon moves for display
L = layoutIcons({ items: [{ key: 'x' }], grid: small, arrange: 'manual', saved: { x: [1, 0, 1] }, obstacles: [widget] });
eq('widget over a saved icon', at('x')[2], false);
// manual overflow keeps those with a saved cell, and the tile
L = layoutIcons({ items: many, grid: small, arrange: 'manual', saved: { f11: [0, 0, 1] } });
eq('manual overflow: saved one shown', at('f11'), [0, 0, true]);
eq('manual overflow: tile', [L.placed.length, L.more.count], [8, 4]);

// ---- saved cells: cleaning, caps, rename ----
eq('clean cells drops junk', cleanCells({ 'DP-1': { a: [1, 2], b: 'x', c: [-1, 0], d: [1.5, 2] }, 'bad key!': { a: [0, 0] }, x: 5 }), { 'DP-1': { a: [1, 2, 0] } });
let cells = withCells({}, 'DP-1', [{ key: 'a', col: 1, row: 1 }], 100);
eq('with cells', cells, { 'DP-1': { a: [1, 1, 100] } });
cells = renamedCells(cells, 'a', 'b');
eq('renamed keeps the cell', cells, { 'DP-1': { b: [1, 1, 100] } });
eq('forget', forgetCells(cells, ['b']), { 'DP-1': {} });
const lots = {};
for (let i = 0; i < MAX_POSITIONS + 20; i++) lots[`n${i}`] = [i % 10, Math.floor(i / 10) % 50, i];
const capped = cleanCells({ 'DP-1': lots })['DP-1'];
eq('cap: at most MAX_POSITIONS', Object.keys(capped).length, MAX_POSITIONS);
eq('cap: least recently moved dropped', [capped.n0, !!capped[`n${MAX_POSITIONS + 19}`]], [undefined, true]);
cells = withCells({ 'DP-1': lots }, 'DP-1', [{ key: 'new', col: 0, row: 0 }], 1e9);
eq('cap after a move keeps the new one', [Object.keys(cells['DP-1']).length, !!cells['DP-1'].new], [MAX_POSITIONS, true]);

// ---- packing and dropping ----
L = layoutIcons({ items: files, grid: small, arrange: 'manual', saved });
eq('clean up packs in flow order', packedMoves(L, small, []).map((m) => [m.key, m.col, m.row]), [['b.txt', 0, 0], ['Zeta', 0, 1], ['alpha', 0, 2], ['a.png', 1, 0]]);
eq('sort by packs the given order', packedMoves(L, small, [], ['alpha', 'Zeta']).map((m) => m.key), ['alpha', 'Zeta']);
let moves = dropMoves(small, [], L, ['b.txt'], 'b.txt', { col: 2, row: 0 });
eq('drop on a free cell', moves, [{ key: 'b.txt', col: 2, row: 0 }]);
moves = dropMoves(small, [], L, ['b.txt'], 'b.txt', { col: 2, row: 2 });
eq('drop on a taken cell: nearest free', moves.length === 1 && !(moves[0].col === 2 && moves[0].row === 2), true);
moves = dropMoves(small, [], L, ['b.txt', 'Zeta'], 'b.txt', { col: 1, row: 1 });
eq('two dropped keep their offset', moves, [{ key: 'b.txt', col: 1, row: 1 }, { key: 'Zeta', col: 1, row: 2 }]);

// ---- drag and drop: what is under the pointer ----
const node = (props, parent = null) => ({ props, parent });
const deskRoot = node({ dropPath: '/h/Desktop' });
const deskIcon = node({ dropPath: '/h/Desktop/Photos' }, deskRoot);
const roots = new Set([deskRoot]);
const isRoot = (n) => roots.has(n);
eq('target: a desktop icon is the desktop', dropTargetOf(node({}, deskIcon), isRoot).kind, 'desk');
eq('target: the desktop root', dropTargetOf(deskRoot, isRoot).root === deskRoot, true);
const filesWin = node({ onFilesDrop: () => 1 });
const filesView = node({ dropPath: '/h/Docs' }, filesWin);
eq('target: a Files folder', dropTargetOf(node({}, filesView), isRoot), { kind: 'dir', dir: '/h/Docs' });
eq('target: dropPath wins over onFilesDrop above it', dropTargetOf(filesView, isRoot).kind, 'dir');
eq('target: the Dock trash', dropTargetOf(node({}, node({ dropTrash: true })), isRoot), { kind: 'trash' });
const term = node({ onFilesDrop: () => 1, onFilesOver: () => 2 });
const tt = dropTargetOf(node({}, term), isRoot);
eq('target: an app that takes files', [tt.kind, typeof tt.fn, typeof tt.over], ['app', 'function', 'function']);
eq('target: an app without onFilesOver', dropTargetOf(node({}, node({ onFilesDrop: () => 1 })), isRoot).over, null);
eq('target: nothing', dropTargetOf(node({}, node({ style: {} })), isRoot), { kind: 'none' });
eq('target: no node', dropTargetOf(null, isRoot), { kind: 'none' });
eq('target: empty dropPath ignored', dropTargetOf(node({ dropPath: '' }), isRoot), { kind: 'none' });
const loop = node({}); loop.parent = loop;
eq('target: a cycle ends', dropTargetOf(loop, isRoot), { kind: 'none' });

// ---- drag and drop: what an icon takes ----
const fItem = (name, extra = {}) => ({ key: name, name, path: `/h/Desktop/${name}`, ...extra });
const photos = fItem('Photos', { dir: true });
const trashPlace = { key: placeKey('trash'), place: 'trash' };
const homePlace = { key: placeKey('home'), place: 'home', path: '/h' };
const diskPlace = { key: placeKey('disk:/media/u/USB'), place: 'drive', path: '/media/u/USB' };
const launcher = { key: appKey('app:notes'), launcher: 'app:notes' };
eq('into: a folder', dropIntoOf(photos), '/h/Desktop/Photos');
eq('into: a file takes nothing', dropIntoOf(fItem('a.txt')), null);
eq('into: the Trash place', dropIntoOf(trashPlace), 'trash');
eq('into: Home', dropIntoOf(homePlace), '/h');
eq('into: a launcher takes nothing', dropIntoOf(launcher), null);
eq('into: nothing', dropIntoOf(null), null);

// ---- drag and drop: the action ----
const note = fItem('note.txt');
const desk = { kind: 'desk', root: deskRoot };
// the disk rule itself is sdk/dragmodel.js's (drag_model_test.mjs): here, another disk is /media
const planOf = (alt) => (paths, dir) => ({ move: !alt && !dir.startsWith('/media/'), paths });
const act = ({ alt, ...o }) => deskDropAction({ dk: 'DP-1', fromDk: 'DP-1', plan: planOf(alt), ...o });
eq('onto a folder icon moves', act({ items: [note], target: desk, hit: photos }), { do: 'transfer', paths: ['/h/Desktop/note.txt'], dir: '/h/Desktop/Photos', move: true });
eq('onto a folder icon with alt copies', act({ items: [note], target: desk, hit: photos, alt: true }).move, false);
eq('onto Home moves', act({ items: [note], target: desk, hit: homePlace }).move, true);
eq('onto a disk copies', act({ items: [note], target: desk, hit: diskPlace }).move, false);
eq('onto the Trash place', act({ items: [note, launcher], target: desk, hit: trashPlace }), { do: 'trash', paths: ['/h/Desktop/note.txt'], launchers: ['app:notes'] });
eq('a folder onto itself: nothing', act({ items: [photos], target: desk, hit: photos, arrange: 'keep' }), { do: 'none' });
eq('a folder onto itself, by hand: a cell', act({ items: [photos], target: desk, hit: photos, arrange: 'manual' }), { do: 'cells' });
eq('launchers only onto a folder', act({ items: [launcher], target: desk, hit: photos }), { do: 'appsOnly' });
eq('a file onto a file, kept arranged: back', act({ items: [note], target: desk, hit: fItem('b.txt') }), { do: 'none' });
eq('empty cell, kept arranged: back', act({ items: [note], target: desk }), { do: 'none' });
eq('empty cell, by hand: stays', act({ items: [note], target: desk, arrange: 'manual' }), { do: 'cells' });
eq('another display, by hand, all displays', act({ items: [note], target: desk, arrange: 'manual', dk: 'HDMI-1', displayMode: 'all' }), { do: 'cross', dk: 'HDMI-1' });
eq('another display, main only: back', act({ items: [note], target: desk, arrange: 'manual', dk: 'HDMI-1' }), { do: 'none' });
eq('into Files', act({ items: [note], target: { kind: 'dir', dir: '/h/Docs' } }), { do: 'transfer', paths: ['/h/Desktop/note.txt'], dir: '/h/Docs', move: true });
eq('into Files with alt copies', act({ items: [note], target: { kind: 'dir', dir: '/h/Docs' }, alt: true }).move, false);
eq('a folder into its own child: nothing', act({ items: [photos], target: { kind: 'dir', dir: '/h/Desktop/Photos/2024' } }), { do: 'none' });
eq('onto Files favourites: nothing', act({ items: [photos], target: { kind: 'dir', dir: 'fav:' } }), { do: 'none' });
eq('launchers into Files: said', act({ items: [launcher], target: { kind: 'dir', dir: '/h/Docs' } }), { do: 'appsOnly' });
eq('files and launchers into Files: the files', act({ items: [note, launcher], target: { kind: 'dir', dir: '/h/Docs' } }).paths, ['/h/Desktop/note.txt']);
eq('onto the Dock trash', act({ items: [note], target: { kind: 'trash' } }).do, 'trash');
const fn = () => true;
eq('onto an app', act({ items: [note], target: { kind: 'app', fn } }), { do: 'app', paths: ['/h/Desktop/note.txt'], fn });
eq('launchers onto an app: said', act({ items: [launcher], target: { kind: 'app', fn } }).do, 'appsOnly');
eq('a Linux window took it', act({ items: [note], target: { kind: 'none' }, taken: 'copy' }), { do: 'linux' });
eq('nothing took it: the theme', act({ items: [note], target: { kind: 'none' } }), { do: 'hook' });
eq('launchers over a Linux window: the theme', act({ items: [launcher], target: { kind: 'none' }, taken: 'copy' }), { do: 'hook' });
eq('places carry no path to drag', act({ items: [homePlace], target: { kind: 'dir', dir: '/h/Docs' } }), { do: 'none' });

// ---- drag and drop: another display, a Linux app's drop ----
L = layoutIcons({ items: files, grid: small, arrange: 'manual', saved });
const taken0 = L.placed.map((p) => `${p.col},${p.row}`);
const cm = crossMoves(small, [], L, ['x1', 'x2'], { col: 0, row: 0 });
eq('cross: two moves', cm.length, 2);
eq('cross: never on a taken cell', cm.some((m) => taken0.includes(`${m.col},${m.row}`)), false);
eq('cross: distinct cells', cm[0].col !== cm[1].col || cm[0].row !== cm[1].row, true);
const freeAt = small.cols - 1;
eq('cross: a free cell is kept', crossMoves(small, [], { placed: [] }, ['x'], { col: freeAt, row: 2 }), [{ key: 'x', col: freeAt, row: 2 }]);
eq('cross: full grid', crossMoves(deskGridOf({ x: 0, y: 0, w: 10, h: 10 }, 'm'), [], { placed: [] }, ['x'], { col: 0, row: 0 }), []);
cells = movedAcross({ 'DP-1': { a: [0, 0, 1], b: [1, 0, 2] } }, 'DP-1', 'HDMI-1', [{ key: 'a', col: 2, row: 1 }], 50);
eq('across: forgotten there, kept here', cells, { 'DP-1': { b: [1, 0, 2] }, 'HDMI-1': { a: [2, 1, 50] } });
eq('linux drop: onto a folder', linuxDropDir(photos, '/h/Desktop'), '/h/Desktop/Photos');
eq('linux drop: onto a file', linuxDropDir(note, '/h/Desktop'), '/h/Desktop');
eq('linux drop: empty space', linuxDropDir(null, '/h/Desktop'), '/h/Desktop');
eq('linux drop: no folder yet', linuxDropDir(null, null), '');
eq('linux drop: the Trash place refuses', linuxDropDir(trashPlace, '/h/Desktop'), null);
eq('linux drop: a disk', linuxDropDir(diskPlace, '/h/Desktop'), '/media/u/USB');

// ---- several displays ----
const ds = [{ key: 'DP-1', main: true }, { key: 'DP-2' }, { key: 'HDMI-1' }];
const items5 = ['a', 'b', 'c', 'd', 'e'].map((key) => ({ key }));
let by = assignDisplays(items5, ds, { mode: 'main' });
eq('main only', [by['DP-1'].length, by['DP-2'].length], [5, 0]);
by = assignDisplays(items5, ds, { mode: 'all', cells: { 'DP-2': { c: [0, 0, 1] }, 'GONE-9': { d: [0, 0, 1] } }, capacity: (k) => (k === 'DP-1' ? 2 : 9) });
eq('all: saved display kept, rest flow from main', [by['DP-1'].map((x) => x.key), by['DP-2'].map((x) => x.key)], [['a', 'b'], ['c', 'd', 'e']]);
eq('three identical monitors told apart by connector', Object.keys(assignDisplays(items5, ds, { mode: 'all' })), ['DP-1', 'DP-2', 'HDMI-1']);
eq('no display', assignDisplays(items5, [], {}), {});

// ---- the keyboard ----
L = layoutIcons({ items: files, grid: small });      // alpha 0,0  Zeta 0,1  a.png 0,2  b.txt 1,0
eq('down', keyTarget(L, 'alpha', 'ArrowDown'), 'Zeta');
eq('up at the top stays', keyTarget(L, 'alpha', 'ArrowUp'), 'alpha');
eq('right', keyTarget(L, 'alpha', 'ArrowRight'), 'b.txt');
eq('right from row 2 goes to the nearest in the next column', keyTarget(L, 'a.png', 'ArrowRight'), 'b.txt');
eq('RTL: left goes to the next column', keyTarget(L, 'alpha', 'ArrowLeft', true), 'b.txt');
eq('RTL: right at the start stays', keyTarget(L, 'alpha', 'ArrowRight', true), 'alpha');
eq('home / end', [keyTarget(L, 'Zeta', 'Home'), keyTarget(L, 'Zeta', 'End')], ['alpha', 'b.txt']);
eq('nothing selected: the first', keyTarget(L, null, 'ArrowDown'), 'alpha');
eq('range', rangeKeys(L.order, 'Zeta', 'b.txt'), ['Zeta', 'a.png', 'b.txt']);
eq('range backwards', rangeKeys(L.order, 'b.txt', 'Zeta'), ['Zeta', 'a.png', 'b.txt']);
eq('range without anchor', rangeKeys(L.order, 'nope', 'Zeta'), ['Zeta']);
const nm = (k) => k;
eq('type-ahead', typeAheadTarget(L.order, nm, 'ze', null), 'Zeta');
eq('type-ahead same letter cycles', typeAheadTarget(L.order, nm, 'a', 'alpha'), 'a.png');
eq('type-ahead same letter twice', typeAheadTarget(L.order, nm, 'aa', 'a.png'), 'alpha');
eq('type-ahead keeps the current while it matches', typeAheadTarget(L.order, nm, 'al', 'alpha'), 'alpha');
eq('type-ahead no match', typeAheadTarget(L.order, nm, 'q', 'alpha'), null);

// ---- launchers ----
eq('clean launchers: Dock rules', cleanLaunchers(['desktop:firefox-esr', { id: 'app:files' }, 'shell:launcher', 'desktop:../x', 'bogus', 'app:files', 'flatpak:org.gnome.Calculator', { id: 'web:mail', missing: 5 }], parseDockId),
  [{ id: 'desktop:firefox-esr' }, { id: 'app:files' }, { id: 'flatpak:org.gnome.Calculator' }, { id: 'web:mail', missing: 5 }]);
eq('lpk-prefixed desktop ids refused', cleanLaunchers(['desktop:lpk-notes'], parseDockId), []);
let r = addLauncher([], 'desktop:firefox-esr', parseDockId);
eq('add', [r.added, r.list], [true, [{ id: 'desktop:firefox-esr' }]]);
eq('add twice', addLauncher(r.list, 'desktop:firefox-esr', parseDockId).added, false);
eq('add invalid', addLauncher([], 'desktop:a/b', parseDockId).added, false);
const full = Array.from({ length: MAX_LAUNCHERS }, (_, i) => `app:a${i}`);
eq('cap at 64', cleanLaunchers([...full, 'app:zz'], parseDockId).length, MAX_LAUNCHERS);
eq('add when full', addLauncher(full, 'app:zz', parseDockId).full, true);
eq('remove', removeLaunchers(['app:files', 'app:notes'], ['app:files'], parseDockId), [{ id: 'app:notes' }]);
r = pruneLaunchers(['app:files', 'app:gone'], (id) => id === 'app:files', 1000, parseDockId);
eq('prune marks missing', [r.list, r.shown, r.changed], [[{ id: 'app:files' }, { id: 'app:gone', missing: 1000 }], ['app:files'], true]);
r = pruneLaunchers(r.list, () => true, 2000, parseDockId);
eq('back again', [r.list, r.changed], [[{ id: 'app:files' }, { id: 'app:gone' }], true]);
r = pruneLaunchers([{ id: 'app:gone', missing: 1 }], () => false, 2 + LAUNCHER_GRACE_MS, parseDockId);
eq('dropped after 30 days', r.list, []);
r = pruneLaunchers([{ id: 'app:gone', missing: 1 }], () => false, 1000, parseDockId);
eq('kept within 30 days', [r.list, r.changed], [[{ id: 'app:gone', missing: 1 }], false]);

// ---- .desktop files ----
const inst = { desktop: new Set(['firefox-esr', 'org.gnome.Nautilus']), flatpak: new Set(['org.gnome.Calculator']) };
eq('installed desktop id', desktopFileApp({ name: 'firefox-esr.desktop' }, inst, dockId), 'desktop:firefox-esr');
eq('a link counts too', desktopFileApp({ name: 'firefox-esr.desktop', link: true }, inst, dockId), 'desktop:firefox-esr');
eq('flatpak export', desktopFileApp({ name: 'org.gnome.Calculator.desktop' }, inst, dockId), 'flatpak:org.gnome.Calculator');
eq('not installed: plain file', desktopFileApp({ name: 'evil.desktop' }, inst, dockId), null);
eq('folder named x.desktop', desktopFileApp({ name: 'firefox-esr.desktop', dir: true }, inst, dockId), null);
eq('not a .desktop', desktopFileApp({ name: 'firefox-esr' }, inst, dockId), null);
eq('path tricks refused', desktopFileApp({ name: '..desktop' }, { desktop: new Set(['.']) }, dockId), null);
eq('just ".desktop"', desktopFileApp({ name: '.desktop' }, inst, dockId), null);

// ---- names ----
eq('RLO dropped', displayName('invoice‮fdp.exe'), 'invoicefdp.exe');
eq('isolates dropped', displayName('a⁦b⁩c'), 'abc');
eq('newline shown as U+FFFD', displayName('two\nlines'), 'two�lines');
eq('ESC shown as U+FFFD', displayName('x\u001b[31m'), 'x�[31m');
eq('zero width dropped', displayName('pay​pal'), 'paypal');
eq('hidden extension', displayName('notes.txt', { hideExtension: true }), 'notes');
eq('folders keep the dot', displayName('v1.2', { hideExtension: true, dir: true }), 'v1.2');
eq('dot file keeps its name', displayName('.bashrc', { hideExtension: true }), '.bashrc');
eq('only invisible: replacement', displayName('‮'), '�');
eq('long names cut', [...displayName('x'.repeat(300))].length, 255);
eq('odd names', [nameIsOdd('a\nb'), nameIsOdd('plain'), nameIsOdd('a‮b')], [true, false, true]);
eq('rename target', [renameTarget('a', ' b '), renameTarget('a', 'a'), renameTarget('a', 'x/y'), renameTarget('a', '..'), renameTarget('a', ''), renameTarget('a', 'é'.repeat(128))], ['b', null, null, null, null, null]);
eq('stem range', [stemRange('photo.jpg'), stemRange('.bashrc'), stemRange('v1.2', true)], [[0, 5], [0, 7], [0, 4]]);

// ---- the Desktop folder ----
const H = '/home/ana';
eq('no file: ~/Desktop', parseDesktopDir('', H), { path: '/home/ana/Desktop' });
eq('localized', parseDesktopDir('XDG_DOCUMENTS_DIR="$HOME/Documentos"\nXDG_DESKTOP_DIR="$HOME/Escritorio"\n', H), { path: '/home/ana/Escritorio' });
eq('$HOME means none', parseDesktopDir('XDG_DESKTOP_DIR="$HOME"', H), { none: 'home' });
eq('$HOME/ means none', parseDesktopDir('XDG_DESKTOP_DIR="$HOME/"', H), { none: 'home' });
eq('absolute home means none', parseDesktopDir('XDG_DESKTOP_DIR="/home/ana"', H), { none: 'home' });
eq('absolute inside home', parseDesktopDir('XDG_DESKTOP_DIR="/home/ana/Desk"', H), { path: '/home/ana/Desk' });
eq('absolute outside home', parseDesktopDir('XDG_DESKTOP_DIR="/etc"', H), { none: 'invalid' });
eq('dot dot', parseDesktopDir('XDG_DESKTOP_DIR="$HOME/../bob/Desktop"', H), { none: 'invalid' });
eq('unquoted', parseDesktopDir('XDG_DESKTOP_DIR=$HOME/Desktop', H), { none: 'invalid' });
eq('last line wins', parseDesktopDir('XDG_DESKTOP_DIR="$HOME/A"\nXDG_DESKTOP_DIR="$HOME/B"', H), { path: '/home/ana/B' });
eq('commented line ignored', parseDesktopDir('# XDG_DESKTOP_DIR="$HOME"\n', H), { path: '/home/ana/Desktop' });
eq('state ok', desktopDirState('/home/ana/Desktop', { dir: true }, H), 'ok');
eq('state missing', desktopDirState('/home/ana/Desktop', null, H), 'missing');
eq('state not a folder', desktopDirState('/home/ana/Desktop', { dir: false }, H), 'notDir');
eq('state home', desktopDirState('/home/ana', { dir: true }, H), 'home');
eq('state above home', desktopDirState('/home', { dir: true }, H), 'home');
eq('state outside', desktopDirState('/etc', { dir: true }, H), 'outside');
eq('state hidden folder (autostart)', desktopDirState('/home/ana/.config/autostart', { dir: true }, H), 'protected');
eq('state applications', desktopDirState('/home/ana/.local/share/applications', { dir: true }, H), 'protected');
eq('state protected flag', desktopDirState('/home/ana/Desk', { dir: true, protected: true }, H), 'protected');
eq('state on a disk', desktopDirState('/media/ana/USB/Desktop', { dir: true }, H), 'ok');
eq('state /media itself', desktopDirState('/media/ana', { dir: true }, H), 'outside');

// ---- preferences ----
eq('defaults', cleanDeskPrefs(null), { on: {}, size: 'm', arrange: 'keep', sortBy: 'name', places: {}, display: 'main', previews: true, launchers: [], cells: {} });
const flow = { id: 'default', desktopIcons: { default: true, places: ['drives'] } };
const classic = { id: 'classic', desktopIcons: { default: true, places: ['home', 'trash'] } };
const ws = { id: 'workspaces', desktopIcons: null };
eq('flow default on, drives', [deskPrefsFor(null, flow, parseDockId).on, deskPrefsFor(null, flow, parseDockId).places], [true, { home: false, trash: false, drives: true, internal: true, network: false }]);
eq('classic home + trash', deskPrefsFor(null, classic, parseDockId).places, { home: true, trash: true, drives: false, internal: false, network: false });
eq('workspaces off', deskPrefsFor(null, ws, parseDockId).on, false);
let raw = deskPrefsPatch(null, 'default', { on: false, size: 'xl', places: { home: true } }, parseDockId);
eq('patch per theme', [deskPrefsFor(raw, flow, parseDockId).on, deskPrefsFor(raw, classic, parseDockId).on], [false, true]);
eq('patch size for all', deskPrefsFor(raw, classic, parseDockId).size, 'xl');
eq('patch places per theme', [deskPrefsFor(raw, flow, parseDockId).places.home, deskPrefsFor(raw, flow, parseDockId).places.drives, deskPrefsFor(raw, classic, parseDockId).places.home], [true, true, true]);
const only = (p) => { const x = deskPrefsFor(deskPrefsPatch(null, 'default', { places: p }, parseDockId), flow, parseDockId).places; return [x.drives, x.internal]; };
eq('internal disks follow disks until chosen (a choice saved before 0.8.10.3)', [only({ drives: false }), only({ drives: true, internal: false }), only({ drives: false, internal: true })], [[false, false], [true, false], [false, true]]);
eq('a theme can ask for internal disks alone', deskPrefsFor(null, { id: 'x', desktopIcons: { default: true, places: ['internal'] } }, parseDockId).places, { home: false, trash: false, drives: false, internal: true, network: false });
raw = deskPrefsPatch(raw, 'default', { arrange: 'free', sortBy: 'colour', display: 'every' }, parseDockId);
eq('patch rejects unknown values', [raw.arrange, raw.sortBy, raw.display], ['keep', 'name', 'main']);
eq('bad theme id ignored', deskPrefsPatch(null, '../x', { on: true }, parseDockId).on, {});
eq('theme.json field', cleanThemeDeskIcons({ default: true, places: ['drives', 'evil'] }), { default: true, places: ['drives'] });
eq('theme.json junk', [cleanThemeDeskIcons('yes'), cleanThemeDeskIcons({ default: 'true' }).default], [null, false]);
eq('thememeta passes it', cleanThemeMeta({ desktopIcons: { default: true, places: ['home'] } }).desktopIcons, { default: true, places: ['home'] });
eq('thememeta without it', cleanThemeMeta({}).desktopIcons, null);

// ---- <DesktopIcons /> props: a style's re-render with the same desktop draws no icon again (0.8.10, idle-rerender) ----
const dsp = () => ({ id: 1, x: 0, y: 0, w: 1920, h: 1080, connector: 'HDMI-A-1' });
const base = (more) => ({ display: dsp(), look: { radius: 6 }, area: { x: 0, y: 32, w: 1920, h: 980 }, menuItems: () => [], onShowInLauncher: () => 1, ...more });
eq('callbacks are on… and menuItems', [isDeskCallback('onDrop'), isDeskCallback('menuItems'), isDeskCallback('once'), isDeskCallback('area')], [true, true, false, false]);
eq('new objects and closures that say the same: same', sameDeskProps(base(), base()), true);
eq('another display: not', sameDeskProps(base(), base({ display: { ...dsp(), x: 1920 } })), false);
eq('another area: not', sameDeskProps(base(), base({ area: { x: 0, y: 0, w: 1920, h: 980 } })), false);
eq('a callback that goes (null hides the item): not', sameDeskProps(base({ onChangeWallpaper: () => 1 }), base({ onChangeWallpaper: null })), false);
eq('null stays null: same', sameDeskProps(base({ onChangeWallpaper: null }), base({ onChangeWallpaper: null })), true);
eq('area as a function is compared as itself', sameDeskProps(base({ area: () => null }), base({ area: () => null })), false);
const fa = () => null;
eq('the same area function: same', sameDeskProps(base({ area: fa }), base({ area: fa })), true);
eq('obstacles with the same rects: same', sameDeskProps(base({ obstacles: [{ x: 1, y: 2, w: 3, h: 4 }] }), base({ obstacles: [{ x: 1, y: 2, w: 3, h: 4 }] })), true);
eq('obstacles that moved: not', sameDeskProps(base({ obstacles: [{ x: 1, y: 2, w: 3, h: 4 }] }), base({ obstacles: [{ x: 9, y: 2, w: 3, h: 4 }] })), false);
eq('a prop that comes: not', sameDeskProps(base(), base({ dropPath: false })), false);
eq('a look one level deeper changed: not', sameDeskProps(base({ look: { label: { color: 'a' } } }), base({ look: { label: { color: 'b' } } })), false);

console.log(`desk-icons-model: ${ok} ok, ${bad} failed`);
if (bad) process.exit(1);
