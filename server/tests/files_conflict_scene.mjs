// files_conflict_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself), #263: an item dragged onto a
// folder that already has its name. Files asks (Cancel, Skip, Keep Both, Replace) instead of always renaming; Replace
// sends the item there to the Trash before the move, Escape cancels with nothing moved, Enter keeps both under a free
// name. The stub's catalog is empty, so the texts are their keys. Prints "ok <name>" or "FAIL <name> <detail>".
import { fsCalls } from './files_conflict_scene_lord.js';
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import Files from '../../apps/files/index.jsx';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const H = '/home/test';

rt.render(h(rt.View, { style: { width: 1100, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: 'files-1', args: {}, focused: true } }, h(Files))));
await flush();
await new Promise((res) => setTimeout(res, 80));
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodeOf = (label) => parents.get([...texts].find(([id, s]) => s === label && inTree(id))?.[0]);
const shown = (label) => [...texts].some(([id, s]) => s === label && inTree(id));
const ev = globalThis.__lordEvent;
const key = async (name) => { globalThis.__lordKey(0, 1, name, '', name.toLowerCase(), 0); globalThis.__lordKey(0, 0, name, '', '', 0); await flush(); };
const drag = async (name, onto) => {
  const a = nodeOf(name), b = nodeOf(onto);
  ev('down', a, 300, 200, 0); await flush();
  ev('move', a, 320, 220, 0); await flush();
  ev('move', b, 400, 300, 0); await flush();
  ev('up', b, 400, 300, 0); await flush();
  await new Promise((res) => setTimeout(res, 20)); await flush();
};
const click = async (label) => { const n = nodeOf(label); ev('down', n, 1, 1, 0); ev('up', n, 1, 1, 0); await flush(); await new Promise((res) => setTimeout(res, 20)); await flush(); };

check('the folder is listed', ['a.txt', 'b.txt', 'Dest'].every(nodeOf));

// a.txt onto Dest, which has an a.txt: asked, nothing moved yet
await drag('a.txt', 'Dest');
check('a taken name asks', shown('files.conflict.title'), JSON.stringify([...texts.values()].slice(-30)));
check('the answers: Cancel, Skip, Keep Both, Replace', ['files.cancel', 'files.conflict.skip', 'files.conflict.keepBoth', 'files.conflict.replace'].every(shown) && !shown('files.conflict.merge'));
check('nothing is moved while it asks', fsCalls.length === 0, JSON.stringify(fsCalls));
await click('files.conflict.replace');
check('Replace: the one there to the Trash, then the move', JSON.stringify(fsCalls) === JSON.stringify([`trash ${H}/Dest/a.txt`, `move ${H}/a.txt ${H}/Dest/a.txt`]), JSON.stringify(fsCalls));
check('the dialog goes away', !shown('files.conflict.title'));

// b.txt onto Dest: Escape cancels, nothing moved or trashed
fsCalls.length = 0;
await drag('b.txt', 'Dest');
check('asked again for b.txt', shown('files.conflict.title'));
await key('Escape');
check('Escape: nothing moved or trashed', fsCalls.length === 0 && !shown('files.conflict.title'), JSON.stringify(fsCalls));

// b.txt again: Enter keeps both (the default), under a free name, nothing trashed
await drag('b.txt', 'Dest');
await key('Enter');
check('Enter: Keep Both, a free name', JSON.stringify(fsCalls) === JSON.stringify([`move ${H}/b.txt ${H}/Dest/b 2.txt`]), JSON.stringify(fsCalls));

// Skip: nothing
fsCalls.length = 0;
await drag('a.txt', 'Dest');
await click('files.conflict.skip');
check('Skip: nothing moved', fsCalls.length === 0 && !shown('files.conflict.title'), JSON.stringify(fsCalls));
process.exit(0);
