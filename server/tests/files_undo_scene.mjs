// files_undo_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): Files' Undo and Redo (Ctrl+Z,
// Ctrl+Shift+Z) over a disk in memory. Move to Trash comes back from the Trash to where it was, a move goes back, a
// rename goes back, and an undo whose name is taken meanwhile is refused with nothing overwritten. The stub's catalog is
// empty, so the texts are their keys. Prints "ok <name>" or "FAIL <name> <detail>".
import { fsCalls, disk, trash, addFile } from './files_undo_scene_lord.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import Files from '../../apps/files/index.jsx';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const settle = async () => { await flush(); await new Promise((res) => setTimeout(res, 300)); await flush(); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const H = '/home/test';

rt.render(h(rt.View, { style: { width: 1100, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: 'files-1', args: {}, focused: true } }, h(Files))));
await flush();
await new Promise((res) => setTimeout(res, 80));
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodeOf = (label) => parents.get([...texts].find(([id, s]) => s === label && inTree(id))?.[0]);
const shownWith = (part) => [...texts].some(([id, s]) => typeof s === 'string' && s.includes(part) && inTree(id));
const ev = globalThis.__lordEvent;
// flags: 1 Shift, 2 Ctrl (runtime/keymap.js nativeKey); the last key's flags are the pointer's modifiers too
const key = async (name, flags = 0, base = name.toLowerCase()) => {
  globalThis.__lordKey(0, 1, name, flags & 2 ? '' : name, base, flags); globalThis.__lordKey(0, 0, name, '', '', flags);
  globalThis.__lordKey(0, 0, 'Control', '', '', 0); await settle();     // the modifiers let go, as a person does
};
const select = async (name) => { const n = nodeOf(name); ev('down', n, 300, 200, 0); ev('up', n, 300, 200, 0); await settle(); };
const drag = async (name, onto) => {
  const a = nodeOf(name), b = nodeOf(onto);
  ev('down', a, 300, 200, 0); await flush();
  ev('move', a, 320, 220, 0); await flush();
  ev('move', b, 400, 300, 0); await flush();
  ev('up', b, 400, 300, 0); await settle();
};

check('the folder is listed', ['a.txt', 'b.txt', 'Dest'].every(nodeOf));

// Move to Trash, then Ctrl+Z: back where it was; Ctrl+Shift+Z: to the Trash again
await select('a.txt');
await key('Delete');
check('Delete sends a.txt to the Trash', !disk.has(`${H}/a.txt`) && trash.size === 1, JSON.stringify(fsCalls));
fsCalls.length = 0;
await key('z', 2);
check('Ctrl+Z puts it back from the Trash', disk.has(`${H}/a.txt`) && trash.size === 0 && fsCalls.join() === `restore ${H}/a.txt`, JSON.stringify(fsCalls));
check('it says what was undone', shownWith('files.undo.undone'));
fsCalls.length = 0;
await key('z', 3, 'z');
check('Ctrl+Shift+Z sends it to the Trash again', !disk.has(`${H}/a.txt`) && trash.size === 1 && fsCalls.join() === `trash ${H}/a.txt`, JSON.stringify(fsCalls));
await key('z', 2);
check('and Ctrl+Z brings it back again', disk.has(`${H}/a.txt`) && trash.size === 0);

// b.txt to the Trash, then a new b.txt appears: the undo is refused, nothing overwritten
fsCalls.length = 0;
await select('b.txt');
await key('Delete');
check('Delete sends only b.txt to the Trash', fsCalls.join() === `trash ${H}/b.txt`, JSON.stringify(fsCalls));
addFile(`${H}/b.txt`);
const newOne = disk.get(`${H}/b.txt`).btime;
fsCalls.length = 0;
await key('z', 2);
check('a taken name refuses the undo', fsCalls.length === 0 && shownWith('files.undo.cantUndo') && shownWith('files.undo.why.taken'), JSON.stringify(fsCalls));
check('the new b.txt is untouched and the old one stays in the Trash', disk.get(`${H}/b.txt`).btime === newOne && trash.size === 1, JSON.stringify([newOne, disk.get(`${H}/b.txt`), trash.size, [...trash.keys()]]));

// a.txt dragged into Dest (a move), Ctrl+Z: back in the home folder
fsCalls.length = 0;
await drag('a.txt', 'Dest');
check('the drag moves a.txt into Dest', disk.has(`${H}/Dest/a.txt`) && !disk.has(`${H}/a.txt`), JSON.stringify(fsCalls));
fsCalls.length = 0;
await key('z', 2);
check('Ctrl+Z moves it back', disk.has(`${H}/a.txt`) && !disk.has(`${H}/Dest/a.txt`) && fsCalls.join() === `rename ${H}/Dest/a.txt ${H}/a.txt`, JSON.stringify(fsCalls));
await key('z', 3, 'z');
check('Ctrl+Shift+Z moves it into Dest again', disk.has(`${H}/Dest/a.txt`));
process.exit(0);
