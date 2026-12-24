// appskin_test.mjs — style packs and app skins (sdk/appskinmodel.js, apps/files/skinmodel.js; docs/THEMES-GUIDE.md
// "Style packs" and "App skins"): what a theme's pack and skins keep after checking, the person's switch per part, what
// lord-server is told, and the view model Files hands a skin. Files with every region stubbed: files_skin_scene.mjs.
//
//   node tests/appskin_test.mjs        (from server/; run_suites.sh runs it when node exists)
import path from 'node:path';
import fs from 'node:fs';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.join(here, '..', '..');
const M = await import(path.join(root, 'sdk/appskinmodel.js'));
const F = await import(path.join(root, 'apps/files/skinmodel.js'));
const S = await import(path.join(root, 'apps/settings/skinmodel.js'));
const T = await import(path.join(root, 'apps/terminal/skinmodel.js'));
const E = await import(path.join(root, 'apps/editor/skinmodel.js'));
const ST = await import(path.join(root, 'apps/store/skinmodel.js'));

let n = 0, bad = 0;
const eq = (name, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${name}: want ${w}, got ${g}`); }
};
const ok = (name, v) => eq(name, !!v, true);

// ---- skins ----
const A = () => null, B = () => null;
const skins = M.cleanSkins({ files: { toolbar: A, sidebar: 'x', nope: B, itemView: B }, nosuchapp: { toolbar: A }, files2: null });
eq('only known apps and regions, only components', Object.keys(skins), ['files']);
eq('files keeps toolbar and itemView', Object.keys(skins.files), ['toolbar', 'itemView']);
eq('no skins from junk', M.cleanSkins('x'), {});
ok('skinFor: the component', M.skinFor(skins, {}, 'files', 'toolbar') === A);
eq('skinFor: layouts off', M.skinFor(skins, { themeParts: { layouts: false } }, 'files', 'toolbar'), null);
eq('skinFor: a region without one', M.skinFor(skins, {}, 'files', 'statusBar'), null);
eq('Settings names its regions', M.APP_REGIONS.settings, ['sidebar', 'home']);
eq('every Files region is named', M.APP_REGIONS.files, ['toolbar', 'addressBar', 'sidebar', 'itemView', 'statusBar', 'contextMenu']);

// ---- parts ----
eq('parts default on', M.STYLE_PARTS.map((p) => M.partOn({}, p)), [true, true, true, true, true]);
eq('a part off', M.partOn({ themeParts: { icons: false } }, 'icons'), false);
eq('partPatch keeps the others', M.partPatch({ themeParts: { icons: false } }, 'sounds', false), { themeParts: { icons: false, sounds: false } });

// ---- tunes ----
eq('a tune', M.cleanTune([[523.25, 120], [0, 40], [784, 200]]), [[523.25, 120], [0, 40], [784, 200]]);
eq('too many notes', M.cleanTune(Array(9).fill([440, 50])), null);
eq('too long in all', M.cleanTune([[440, 1000], [440, 1000], [440, 600]]), null);
eq('a note too high', M.cleanTune([[9000, 100]]), null);
eq('a note too short', M.cleanTune([[440, 5]]), null);
eq('not numbers', M.cleanTune([['440', 100]]), null);
eq('empty', M.cleanTune([]), null);
// the same limits as lord-server's (server/src/sound/snd.h)
const snd = fs.readFileSync(path.join(root, 'server/src/sound/snd.h'), 'utf8');
eq('MAX_NOTES matches snd.h', Number(/SND_SCHEME_NOTES (\d+)/.exec(snd)[1]), M.MAX_NOTES);
eq('MAX_TUNE_MS matches snd.h', Number(/SND_SCHEME_MAX_MS (\d+)/.exec(snd)[1]), M.MAX_TUNE_MS);
const sndc = fs.readFileSync(path.join(root, 'server/src/sound/snd.c'), 'utf8');
ok('every sound event is one snd_set_scheme knows', M.SOUND_EVENTS.every((e) => sndc.includes(`"${e}"`)));

// ---- cursors, fonts, icons ----
eq('cursors', M.cleanCursors({ fill: '#FFFFFF', outline: '#000000' }), { fill: '#ffffff', outline: '#000000' });
eq('cursors: a bad colour', M.cleanCursors({ fill: 'white', outline: '#000000' }), null);
eq('a family', M.cleanFamily('DejaVu Sans'), 'DejaVu Sans');
eq('a family with a path', M.cleanFamily('../../x'), null);
eq('an image icon', M.cleanIcon('assets/icons/folder.png'), 'assets/icons/folder.png');
eq('an icon outside assets', M.cleanIcon('/etc/x.png'), null);
eq('an icon going up', M.cleanIcon('assets/../x.png'), null);
eq('an icon that is a URL', M.cleanIcon('https://x/y.png'), null);
const Comp = () => null;
const pack = M.cleanStylePack({
  icons: { apps: { files: Comp, 'bad name!': Comp }, files: { folder: 'assets/f.png', text: 7 }, toolbar: { back: Comp, launch: Comp }, other: { x: Comp } },
  cursors: { fill: '#ffffff', outline: '#000000' },
  sounds: { startup: [[523, 100]], notify: [[1, 1]], boom: [[440, 100]] },
  fonts: { family: 'DejaVu Sans' },
});
eq('pack icons kept', [Object.keys(pack.icons.apps), Object.keys(pack.icons.files), Object.keys(pack.icons.toolbar)], [['files'], ['folder'], ['back']]);
eq('pack sounds kept', Object.keys(pack.sounds), ['startup']);
eq('pack parts', M.packParts(pack, skins), ['icons', 'cursors', 'sounds', 'fonts', 'layouts']);
eq('no pack, no parts', M.packParts(M.cleanStylePack(null), {}), []);
ok('packIcon', M.packIcon(pack, {}, 'toolbar', 'back') === Comp);
eq('packIcon with icons off', M.packIcon(pack, { themeParts: { icons: false } }, 'toolbar', 'back'), null);
eq('packIcon: not an own property', M.packIcon(pack, {}, 'files', 'constructor'), null);
eq('effects', M.packEffects(pack, {}), { cursors: { fill: '#ffffff', outline: '#000000' }, sounds: { startup: [[523, 100]], notify: null, error: null, emptyTrash: null }, font: 'DejaVu Sans' });
eq('effects with everything off', M.packEffects(pack, { themeParts: { cursors: false, sounds: false, fonts: false } }),
  { cursors: null, sounds: { startup: null, notify: null, error: null, emptyTrash: null }, font: null });

// ---- freezing ----
const fn = () => 1;
const model = M.freezeModel({ a: { b: [1, { c: 2 }] }, act: { go: fn } });
ok('frozen deep', Object.isFrozen(model) && Object.isFrozen(model.a.b[1]) && Object.isFrozen(model.act));
ok('functions kept', model.act.go === fn && !Object.isFrozen(fn));

// ---- Files' view model ----
const entries = [
  { name: 'Docs', path: '/h/Docs', dir: true, size: 0, mtime: 5 },
  { name: 'a.txt', path: '/h/a.txt', dir: false, size: 12, mtime: 6, secret: 'internal' },
];
const vm = F.filesViewModel({
  loc: { type: 'dir', path: '/h' }, title: 'Home', crumbs: [{ label: 'Home', folder: true }], readOnly: false, writable: true,
  canBack: true, canForward: false, canUp: false, view: 'icons', views: ['icons', 'list'], sort: { by: 'name', desc: false }, zoom: 0, query: '',
  items: entries, selected: new Set(['/h/a.txt']), cut: new Set(), renaming: null, places: [{ id: 'home', label: 'Home', kind: 'folder', folder: 'home', selected: true, extra: 1 }],
  statusText: '1 of 2 selected', canPaste: false, FileIcon: fn, folderKindOf: (p) => (p === '/h/Docs' ? 'documents' : null),
}, { open: fn });
eq('items are copies with only what a skin needs', Object.keys(vm.items[1]), ['key', 'name', 'label', 'dir', 'size', 'mtime', 'kind', 'folder', 'ext', 'selected', 'cut', 'renaming']);
eq('kinds', vm.items.map((x) => x.kind), ['folder', 'text']);
eq('a special folder says its kind (#303), a file and an ordinary folder null', vm.items.map((x) => x.folder), ['documents', null]);
eq('selection', [vm.selection.count, vm.selection.keys], [1, ['/h/a.txt']]);
eq('details of the selected item', vm.details.name, 'a.txt');
eq('places keep their own fields only', Object.keys(vm.places[0]), ['id', 'label', 'kind', 'folder', 'selected']);
eq('a place says its folder kind (#303)', vm.places[0].folder, 'home');
eq('history', vm.history, { back: true, forward: false, up: false });
ok('the actions are Files\'', vm.actions.open === fn);
eq('split view off: no other pane', vm.split, { on: false, side: 'start', other: null, canTransfer: false });
{
  const sv = F.filesViewModel({ loc: { type: 'dir', path: '/h' }, title: 'Home', crumbs: [], views: [], sort: { by: 'name' }, items: [], selected: new Set(), cut: new Set(), places: [],
    split: { side: 'end', title: 'Docs', loc: { type: 'dir', path: '/h/Docs', secret: 1 }, canTransfer: true } }, {});
  eq('split view on: the side and the other pane\'s place, only what a skin needs', sv.split, { on: true, side: 'end', other: { type: 'dir', path: '/h/Docs', title: 'Docs' }, canTransfer: true });
  const tv = F.filesViewModel({ loc: { type: 'dir', path: '/h' }, title: 'Home', crumbs: [], views: [], sort: { by: 'name' }, items: [], selected: new Set(), cut: new Set(), places: [],
    split: { side: 'bogus', title: 'Trash', loc: { type: 'trash', path: '/x' } } }, {});
  eq('split view: a place that is not a folder has no path; an unknown side is the start', [tv.split.side, tv.split.other.path, tv.split.canTransfer], ['start', null, false]);
}

// ---- the address bar ----
eq('address ~', F.addressPath('~', '/home/u', '/x'), '/home/u');
eq('address ~/Docs', F.addressPath('~/Docs/', '/home/u', '/x'), '/home/u/Docs');
eq('address relative', F.addressPath('b/c', '/home/u', '/home/u/a'), '/home/u/a/b/c');
eq('address ..', F.addressPath('/home/u/../../etc', '/home/u', null), '/etc');
eq('address above /', F.addressPath('/../..', '/home/u', null), '/');
eq('address empty', F.addressPath('  ', '/home/u', '/'), null);
eq('address relative without a folder', F.addressPath('x', '/home/u', null), null);
eq('address with a newline', F.addressPath('/a\nb', '/home/u', null), null);

// ---- Settings' view model ----
const G = () => null;
const svm = S.settingsViewModel({ atHome: false, section: 'sound', query: '', tr: (k) => `T:${k}`, SectionIcon: G, userName: 'Ana', admin: true,
  groups: [[['network', G, '#00f', 'x'], ['sound', G, '#f00', '♪']], [['privacy', G, '#0f0', G]]], groupIndex: [1, 3] }, { open: fn });
eq('settings: groups by their names', svm.groups.map((g) => [g.id, g.label]), [['connect', 'T:settings.skin.group.connect'], ['system', 'T:settings.skin.group.system']]);
eq('settings: sections', svm.groups[0].sections.map((x) => [x.id, x.selected]), [['network', false], ['sound', true]]);
eq('settings: the open section', [svm.section, svm.title], ['sound', 'T:settings.section.sound']);
eq('settings: at home no section', S.settingsViewModel({ atHome: true, section: 'sound', query: '', tr: (k) => k, groups: [], groupIndex: [] }, {}).section, null);
ok('settings: a section has no page component', !('Body' in svm.groups[0].sections[0]) && Object.keys(svm.groups[0].sections[0]).join() === 'id,label,color,glyph,selected');

// ---- the Terminal's view model ----
eq('terminal regions', M.APP_REGIONS.terminal, ['tabBar', 'statusBar', 'contextMenu']);
const tvm = T.terminalViewModel({ tabs: [{ id: 3, title: 'a', active: true, extra: 1 }, { id: 4, title: 'b', busy: 1 }], status: { cwd: '~', process: 'vim', busy: true, cols: 80.5, rows: 24, pid: 9 },
  broadcast: false, label: (id) => `L:${id}` }, { command: fn });
eq('terminal: tabs', tvm.tabs.map((x) => Object.keys(x).join()), ['key,title,color,active,busy,bell,index', 'key,title,color,active,busy,bell,index']);
eq('terminal: status keeps no pid', Object.keys(tvm.status), ['cwd', 'process', 'busy', 'shell', 'cols', 'rows']);
eq('terminal: cols are whole', tvm.status.cols, 80);
eq('terminal: commands are the closed list', tvm.commands.map((c) => c.id), T.SKIN_COMMANDS);
eq('terminal: a command on the list', T.skinCommand('copy'), 'copy');
eq('terminal: one that is not', T.skinCommand('write'), null);
ok('terminal: no command writes to a session', !T.SKIN_COMMANDS.some((c) => /write|type|send|paste[A-Z]|run/.test(c)));

// ---- the Text Editor's view model ----
eq('editor regions', M.APP_REGIONS.editor, ['toolbar', 'tabBar', 'statusBar', 'contextMenu']);
const evm = E.editorViewModel({ tabs: [{ id: 1, name: 'a.txt', dirty: true, active: true, text: 'secret' }],
  status: { line: 3, col: 7.9, cursors: 1, selected: 0, language: 'JS', indent: '2', eol: 'weird', message: { text: 'Saved', ok: true, extra: 1 } }, label: (id) => id }, { command: fn });
eq('editor: tabs carry no text', Object.keys(evm.tabs[0]), ['key', 'name', 'dirty', 'active', 'index']);
eq('editor: status', [evm.status.line, evm.status.col, evm.status.eol, evm.status.message], [3, 7, 'LF', { text: 'Saved', ok: true }]);
eq('editor: commands are the closed list', evm.commands.map((c) => c.id), E.SKIN_COMMANDS);
eq('editor: one that is not', E.skinCommand('insert'), null);

// ---- the Store's view model ----
eq('store regions', M.APP_REGIONS.store, ['sidebar', 'toolbar']);
const svm2 = ST.storeViewModel({ pages: [{ id: 'discover', label: 'D', group: 'store' }, { id: 'updates', label: 'U', count: 3, group: 'store' }, { id: 'wine', label: 'W', group: 'origin', soon: true, count: -1 }],
  page: 'updates', title: 'U', inApp: false, query: 'x', searchHint: 'h', refresh: { title: 'R', busy: false, run: fn } }, { go: fn });
eq('store: pages', svm2.pages.map((p) => [p.id, p.count, p.selected, p.soon]), [['discover', 0, false, false], ['updates', 3, true, false], ['wine', 0, false, true]]);
eq('store: refresh carries no function', Object.keys(svm2.refresh), ['title', 'busy']);

// ---- the shared shapes ----
const bar = M.commandBar({ title: 'T', commands: [{ id: 'a', label: 'A', run: fn }, { id: 'b', label: 'B', disabled: true }, null, { label: 'no id' }] });
eq('commandBar: plain commands', bar.commands.map((c) => Object.keys(c).join()), ['id,label,disabled,active', 'id,label,disabled,active']);
eq('pickCommand: on the list', M.pickCommand(bar, 'a'), 'a');
eq('pickCommand: disabled', M.pickCommand(bar, 'b'), null);
eq('pickCommand: not on the list', M.pickCommand(bar, 'c'), null);
const pane = M.listPane({ title: 'P', items: [{ key: 1, label: 'one', detail: 2, selected: 1, body: 'secret' }, { label: 'no key' }] });
eq('listPane: items', pane.items, [{ key: '1', label: 'one', detail: '2', selected: true }]);
eq('pickItem', [M.pickItem(pane, 1), M.pickItem(pane, '2')], ['1', null]);
const N = await import(path.join(root, 'apps/notes/skinmodel.js'));
const nm = N.notesModels({ notes: [{ slug: 's', title: 'T', date: 'd', selected: true }], query: '', title: 'T', mode: 'edit', onDesktop: false, has: false }, (k) => k, {});
eq('notes: without a note only New', nm.bar.commands.map((c) => c.id), ['new']);

// ---- a skin's dates (BUG-8 of the 0.8.9.6.2 QA): an item's mtime is milliseconds, and no skin takes it for seconds ----
{
  const ms = Date.UTC(2026, 10, 26, 12, 0, 0);
  const it = F.skinItem({ path: '/h/a', name: 'a', dir: true, mtime: ms }, { selected: new Set(), cut: new Set(), renaming: null });
  eq('files: an item keeps lord.fs\'s mtime in milliseconds', it.mtime, ms);
  eq('files: that is the day it was changed, with its year', new Date(it.mtime).getUTCFullYear(), 2026);
  const sized = (name, size, disk) => F.skinItem({ path: `/h/${name}`, name, dir: false, mtime: ms, size, disk }, { selected: new Set(), cut: new Set(), renaming: null }).size;
  eq('files: a safe is as large as what its file takes, any other file as it is', [sized('P.safe', 100e9, 7e9), sized('P.img', 100e9, 7e9), sized('P.safe', 5e9, undefined)], [7e9, 100e9, 5e9]);
  const themes = path.join(root, 'themes');
  for (const th of fs.readdirSync(themes)) {
    const dir = path.join(themes, th, 'skins');
    if (!fs.existsSync(dir)) continue;
    for (const f of fs.readdirSync(dir).filter((x) => /\.jsx?$/.test(x))) {
      const src = fs.readFileSync(path.join(dir, f), 'utf8');
      eq(`${th}/skins/${f}: no mtime taken for seconds (× 1000)`, /mtime\s*\*\s*1000/.test(src), false);
      if (/\.mtime\b/.test(src) && f === 'files.jsx') ok(`${th}/skins/${f}: a date with its year (formatDate 'numeric', as Files' list)`, /formatDate\([^)]*'numeric'\)/.test(src));
    }
  }
}

// ---- (QA Round 7, HL-1) a skin's context menu that holds a person's row ----
{
  const share = { label: 'Share with an Android app', handsDeny: 'never', onClick: () => {} };
  const trash = { label: 'Empty Trash', final: true, onClick: () => {} };
  const plain = { label: 'Open', onClick: () => {} };
  eq('no person row: nothing', M.skinMenuMark([plain, '-', { label: 'More', submenu: [plain] }], undefined), null);
  eq('a never row: the whole menu never', M.skinMenuMark([plain, share], undefined), { handsDeny: 'never' });
  eq('a final row: the whole menu final', M.skinMenuMark([trash, '-', plain], undefined), { handsFinal: true });
  eq('a person row (true) in a submenu', M.skinMenuMark([{ label: 'More', submenu: [{ label: 'x', handsDeny: true }] }], undefined), { handsDeny: true });
  eq('never wins over final and true', M.skinMenuMark([trash, { handsDeny: true, label: 'y' }, { label: 'z', submenu: [share] }], undefined), { handsDeny: 'never' });
  eq('a submenu that is not a list yet: never', M.skinMenuMark([{ label: 'Open with', submenu: () => [] }], undefined), { handsDeny: 'never' });
  eq('a danger row only: auto, as LordOS\'s own menus count it', M.skinMenuMark([plain, { label: 'Delete', danger: true }], undefined), { handsFinal: 'auto' });
  eq('a destructive row in a submenu: auto', M.skinMenuMark([{ label: 'More', submenu: [{ label: 'Erase', destructive: true }] }], undefined), { handsFinal: 'auto' });
  eq('a danger row that says final: false: nothing', M.skinMenuMark([{ label: 'Remove from list', danger: true, final: false }], undefined), null);
  eq('final wins over auto', M.skinMenuMark([{ label: 'Delete', danger: true }, trash], undefined), { handsFinal: true });
  eq('a skin that carries the marks itself: nothing', M.skinMenuMark([share, trash], true), null);
  eq('only true counts as carrying them', M.skinMenuMark([share], 'yes'), { handsDeny: 'never' });
  const src = fs.readFileSync(path.join(root, 'sdk/appskins.jsx'), 'utf8');
  ok('SkinRegion marks a contextMenu skin by skinMenuMark', /region === 'contextMenu' \? skinMenuMark\(model && model\.items, ownMarks\(C\)\) : null/.test(src));
  // (QA Round 7 review, L3) only an official theme (bundled, code-signed) can say handsMarks: app skins are never a
  // community theme's (sdk/themeapi.js gives it no registerAppSkins, and no list of names reaches it)
  ok('a community theme gets no registerAppSkins', !/registerAppSkins/.test(fs.readFileSync(path.join(root, 'sdk/themeapi.js'), 'utf8')));
  ok('handsMarks counts only as an own, plain true (a getter or a throw: no)', /const ownMarks = \(C\) => \{ try \{ return Object\.getOwnPropertyDescriptor\(C, 'handsMarks'\)\?\.value === true; \} catch \(e\) \{ return false; \} \};/.test(src));
  ok('the wrapper is a menu (handsPopup) holding a mark of no size, so keys are refused too', /\{ \.\.\.mark, handsPopup: true, style: \{[^}]*pointerEvents: 'box-none' \} \},\s*createElement\(View, \{ \.\.\.mark, style: \{ position: 'absolute', left: 0, top: 0, width: 0, height: 0 \} \}\), drawn\)/.test(src));
}

console.log(`appskin-test: ${n} checks, ${bad} failures`);
process.exit(bad ? 1 : 0);
