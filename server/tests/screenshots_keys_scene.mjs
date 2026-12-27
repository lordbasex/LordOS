// screenshots_keys_scene.mjs — a scene of tests/textfield_menu_test.mjs (GitHub #554; not run by itself): the Screenshots
// toolbar (apps/screenshots/index.jsx) open while a name is typed in another window. Its keys (the arrows, Enter, Space,
// Esc) are its own only while it has the keyboard: right after it shows and after a press on it or on its Options menu. A
// press outside, another window in front or a text field that takes the focus gives them to the window: the arrows move
// the caret, Enter commits the name, and nothing is captured. Real key events through sdk/shortcuts.js.
// Prints one line per check: "ok <name>" or "FAIL <name> <detail>".
import React, { useState } from 'react';
import * as rt from '@lordos/runtime';
import '@lordos/sdk';                                  // its stubs first (the shim), then the modules below
import { enableShellLayers } from '../../sdk/layers.js';
import { AppWindowContext, TextInput } from '../../sdk/components.jsx';
import { configureWindows, wm } from '../../sdk/windows.js';
import { settings } from '../../sdk/settings.js';
import { resetShortcuts } from '../../sdk/shortcuts.js';
import Screenshots, { openToolbar } from '../../apps/screenshots/index.jsx';
import { bar } from '../../apps/screenshots/state.js';
import shotsEn from '../../assets/locales/en/screenshots.json';

const { styles, parents, removed, texts } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const sleep = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  console.log(g === w ? `ok ${name}` : `FAIL ${name} got ${g}, want ${w}`);
};

const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'screenshots' ? JSON.stringify(shotsEn) : shellCatalog(lang, ns));
lord.perms = { get: () => 'allow', names: () => [] };
lord.wayland = new Proxy({}, { get: () => () => undefined });
lord.fs = new Proxy({ createAsync: undefined, readAsync: undefined, home: () => '/home/test', stat: () => { throw new Error('ENOENT'); } }, { get: (o, k) => (k in o ? o[k] : () => undefined) });
let shots = 0;
lord.media = new Proxy({ screenshot: () => { shots++; return 100 + shots; }, info: () => ({ width: 1920, height: 1080 }) }, { get: (o, k) => (k in o ? o[k] : () => undefined) });
lord.screen.displays = [{ id: 1, x: 0, y: 0, w: 1920, h: 1080, main: true, scale: 100 }];
globalThis.__lordScreen();
configureWindows({ apps: [{ id: 'screenshots', name: 'Screenshots', size: [440, 420] }, { id: 'files', name: 'Files', size: [800, 600] }, { id: 'notes', name: 'Notes', size: [800, 600] }] });
enableShellLayers();
resetShortcuts();
settings.set({ screenshots: { mode: 'full' } });

let value = 'name', commits = 0, focusField = null;
let outside = null;
function Desk() {
  const [v, setV] = useState('name');
  const [on, setOn] = useState(false);
  value = v;
  focusField = setOn;
  return h(rt.View, { style: { width: 1920, height: 1080 } },
    h(rt.View, { ref: (n) => { outside = n; }, style: { width: 300, height: 300 } }),
    on ? h(TextInput, { value: v, onChange: setV, onSubmit: () => { commits++; }, autoFocus: true }) : null,
    h(AppWindowContext.Provider, { value: { id: 'screenshots', focused: false, args: null } }, h(rt.View, { style: { width: 640, height: 50 } }, h(Screenshots))));
}
const CODES = { Escape: 1, Enter: 28, ArrowLeft: 105, ArrowRight: 106, ArrowDown: 108, x: 45, y: 21 };
const key = async (k) => { const s = k.length === 1 ? k : ''; __lordKey(CODES[k], 1, k, s, s, 0); __lordKey(CODES[k], 0, k, '', s, 0); await flush(); };
const press = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return parents.has(id); };
const nodeOf = (pred) => [...styles].find(([id, s]) => inTree(id) && pred(s))?.[0];
const text = (s) => [...texts].find(([id, x]) => x === s && inTree(id))?.[0];

wm.open('files');
rt.render(h(Desk));
await flush();
openToolbar();
await flush();
check('the bar shows', !!wm.get('screenshots')?.pip, true);
await key('ArrowRight');
check('right after it shows, the arrows are the bar\'s', !!bar.get().ring, true);

// the report: back to Files, a name being edited
await sleep(450);
focusField(true);
await flush();
check('a field takes the focus: the bar lets go of its ring', bar.get().ring, null);
await key('ArrowLeft');
await key('ArrowLeft');
await key('x');
check('the arrows move the caret of the name', value, 'naxme');
check('and not the bar', bar.get().ring, null);
await key('Enter');
await sleep(300);
await flush();
check('Enter commits the name', commits, 1);
check('and captures nothing', shots, 0);
await key('Escape');
check('Esc is the window\'s: the bar stays', !!wm.get('screenshots')?.pip, true);

// a press on the bar gives its keys back; a press outside takes them away
const mode = nodeOf((s) => s.width === 34 && s.height === 34);
await press(mode);
await key('ArrowRight');
check('a press on the bar: its keys again', !!bar.get().ring, true);
await press(outside.id);
await key('ArrowRight');
check('a press outside: not any more', bar.get().ring, null);

// its Options menu hangs outside its frame: a press there is still on the bar
await press(mode);
bar.set({ menu: true, page: 'main', lit: -1 });
await flush();
const row = text('10 Seconds');
check('the menu shows its rows', !!row, true);
await press(parents.get(row));                          // the <Text>: a raw text has no events of its own
await key('ArrowDown');
check('a press in its Options menu keeps its keys', bar.get().menu && bar.get().lit >= 0, true);
bar.set({ menu: false, page: 'main', lit: -1 });
await flush();

// another window comes to the front
await press(mode);
await key('ArrowRight');
check('the bar has the keys', !!bar.get().ring, true);
wm.open('notes');
await flush();
await key('ArrowRight');
check('another window in front: they are the window\'s', bar.get().ring, null);

// asked for again while it shows
openToolbar();
await key('ArrowRight');
check('asked for again: its keys', !!bar.get().ring, true);
const before = shots;
bar.set({ ring: null });
await key('Escape');
check('and Esc closes it', !!wm.get('screenshots')?.pip, false);
check('nothing was captured', shots - before, 0);
process.exit(0);
