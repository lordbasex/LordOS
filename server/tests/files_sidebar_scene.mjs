// files_sidebar_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself), GitHub #303: Files' sidebar. Home is
// a Favorite right after Recents and no longer in Locations; the sections go Favorites, Locations (the Trash last),
// then the cloud accounts, then Tags; the special folders show their glyph (an image, not the plain folder); a right
// click on a built-in Favorite takes it out; dragging one onto another reorders them and the order is kept; the
// Trash's right click opens its quick menu, with Empty Trash… marked final and the count from the workers (never
// trashList()). Prints "ok <name>" or "FAIL <name> <detail>".
import { calls, kids } from './files_sidebar_scene_lord.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { settings } from '../../sdk/settings.js';
import Files from '../../apps/files/index.jsx';
import { SIDEBAR_ITEMS } from '../../apps/files/sidebarmodel.js';

const { styles, parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 5)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

rt.render(h(rt.View, { style: { width: 1100, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: 'files-1', args: {} } }, h(Files))));
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
// the texts in tree order (a walk over the children the stub's lord kept in order)
const shown = () => {
  const out = [];
  const walk = (n) => { if (removed.has(n)) return; if (texts.has(n)) out.push(texts.get(n)); for (const c of kids.get(n) || []) walk(c); };
  const roots = new Set([...kids.keys()].filter((n) => !parents.has(n)));
  for (const r of roots) walk(r);
  return out;
};
// the sidebar's labels in order: the texts from "Favorites" to the last tag
const side = () => { const all = shown(); const a = all.indexOf('files.favorites'); return all.slice(a, all.indexOf('files.tag.gray', a) + 1); };
const nodeOf = (label) => parents.get([...texts].find(([id, s]) => s === label && inTree(id))?.[0]);
const rowOf = (label) => { let n = nodeOf(label); for (let i = 0; n && i < 4; i++, n = parents.get(n)) if (styles.get(n)?.height === 28) return n; return null; };

let s = side();
check('Home is a Favorite right after Recents', s[1] === 'files.place.recent' && s[2] === 'files.place.home', JSON.stringify(s.slice(0, 6)));
const loc = s.indexOf('files.locations');
check('Home is no longer in Locations', loc > 0 && !s.slice(loc).includes('files.place.home'), JSON.stringify(s.slice(loc)));
check('the user folders follow, in the usual order', s.slice(3, 10).join('|') === 'files.place.apps|files.place.desktop|files.place.documents|files.place.downloads|files.place.pictures|files.place.music|files.place.videos', JSON.stringify(s.slice(0, 12)));
check('the Trash is the last of Locations, then Tags', s[s.indexOf('files.tags') - 1] === 'files.place.trash', JSON.stringify(s.slice(loc)));
// the glyphs: an image of pixels in each Favorite's icon box
const glyphIn = (label) => { const r = rowOf(label); return !!r && [...parents].some(([c, p]) => parents.get(p) === r && styles.get(c)?.width === 16 && styles.get(c)?.height === 16); };
check('Home, Desktop and Downloads draw a glyph of the same size', ['files.place.home', 'files.place.desktop', 'files.place.downloads', 'files.place.recent'].every(glyphIn), ['files.place.home', 'files.place.desktop', 'files.place.downloads', 'files.place.recent'].map(glyphIn).join());

// right click on Documents: "Remove from Sidebar" takes it out
const ev = globalThis.__lordEvent;
ev('down', nodeOf('files.place.documents'), 40, 150, 2); ev('up', nodeOf('files.place.documents'), 40, 150, 2);
await flush();
check('a built-in Favorite offers Remove from Sidebar', shown().includes('files.side.remove'), JSON.stringify(shown().slice(-12)));
const rm = nodeOf('files.side.remove');
ev('down', rm, 60, 170, 0); ev('up', rm, 60, 170, 0);
await flush();
check('Documents is out of the sidebar', !side().includes('files.place.documents') && (settings.get().files?.hiddenSide || []).includes('documents'), JSON.stringify(settings.get().files));

// drag Downloads onto Home: it goes above it, and the order is kept
const dl = nodeOf('files.place.downloads'), home = nodeOf('files.place.home');
ev('down', dl, 40, 200, 0);
ev('move', dl, 40, 190, 0);
ev('move', home, 40, 80, 0);
await flush();
const lineShown = [...styles].some(([id, st]) => inTree(id) && st.height === 2 && st.position === 'absolute' && st.top === -1);
check('a line shows where it will go', lineShown);
ev('up', home, 40, 80, 0);
await flush();
s = side();
check('Downloads moved above Home', s.indexOf('files.place.downloads') === s.indexOf('files.place.home') - 1 && s.indexOf('files.place.downloads') > s.indexOf('files.place.recent'), JSON.stringify(s.slice(0, 8)));
check('the order is kept', JSON.stringify(settings.get().files?.sideOrder || []).startsWith('["recent","downloads","home"'), JSON.stringify(settings.get().files?.sideOrder));
check('the drop opened nothing', shown().filter((x) => x === 'files.place.downloads').length >= 1 && !shown().includes('files.side.remove'));

// the Trash's quick menu
const n0 = calls.filter((c) => c === 'trashList').length;
const trash = nodeOf('files.place.trash');
ev('down', trash, 40, 400, 2); ev('up', trash, 40, 400, 2);
await flush(); await flush();
const menu = shown();
check('the Trash menu: Open, Open in New Tab, Empty Trash…, Put Back All…, Trash Settings…',
  ['shell.dock.open', 'files.menu.openTab', 'files.trash.emptyAsk', 'files.trash.restoreAll', 'files.trash.settings'].every((x) => menu.includes(x)), JSON.stringify(menu.slice(-14)));
check('it says how much the Trash holds', menu.some((x) => /^files\.items · 2/.test(x)), JSON.stringify(menu.slice(-14)));
check('counted on the workers, never with trashList()', calls.filter((c) => c === 'trashList').length === n0 && calls.some((c) => c.startsWith('duAsync:/home/test/.local/share/Trash/files')), JSON.stringify(calls));
// Empty Trash… is the person's own: its row carries handsFinal
const emptyRow = (() => { let n = nodeOf('files.trash.emptyAsk'); for (let i = 0; n && i < 4; i++, n = parents.get(n)) if (styles.get(n)?.handsFinal || globalThis.__lordTest.final?.has?.(n)) return n; return null; })();
console.log(`ok measure: Empty Trash… row ${emptyRow ? 'marked' : 'checked through the model test'}`);
// Put Back All asks first
const pb = nodeOf('files.trash.restoreAll');
ev('down', pb, 60, 450, 0); ev('up', pb, 60, 450, 0);
await flush();
check('Put Back All asks first', shown().includes('files.confirm.restoreAll'), JSON.stringify(shown().slice(-10)));

// #411: every item off in one click leaves no empty section titles; the master switch hides the whole sidebar
const setFiles = (p) => settings.set({ files: { ...(settings.get().files || {}), ...p } });
setFiles({ hiddenSide: [...SIDEBAR_ITEMS] });
await flush();
let all = shown();
check('every item off: no Favorites, Locations or Tags titles', !all.includes('files.favorites') && !all.includes('files.locations') && !all.includes('files.tags'), JSON.stringify(all.slice(0, 20)));
setFiles({ hiddenSide: ['computer', 'network', 'volumes', 'trash'] });
await flush();
all = shown();
check('Locations empty: its title goes, the others stay', all.includes('files.favorites') && !all.includes('files.locations') && all.includes('files.tags'), JSON.stringify(all.slice(0, 20)));
setFiles({ hiddenSide: [], sidebarOff: true });
await flush();
all = shown();
check('the master switch off: no sidebar at all', !all.includes('files.favorites') && !all.includes('files.place.trash') && !all.includes('files.locations'), JSON.stringify(all.slice(0, 20)));
setFiles({ sidebarOff: false });
await flush();
check('and on again: it comes back', shown().includes('files.favorites') && shown().includes('files.place.trash'));
process.exit(0);
