// notes_clip_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): Notes' editor
// (apps/notes/NoteEditor.jsx) and the clipboard panel's full view (sdk/clipboard.js, ❖⇧V). QA Round 12, NC-1: after a pick
// from the panel (its row, then Paste) the text landed at the caret, but what was typed next went to the end of the
// note's first line. Synthetic text only. Prints "ok <name>" or "FAIL <name> <detail>".
import './battery_settings_scene_stubs.js';
import React, { useState } from 'react';
import * as rt from '@lordos/runtime';
import { enableShellLayers } from '../../sdk/layers.js';
import { AppHost } from '../../sdk/components.jsx';
import { registerBuiltinApp, wm } from '../../sdk/windows.js';
import { ClipboardPanel, clipboard, openClipboardPanel, clipboardPanel } from '../../sdk/clipboard.js';
import { NoteEditor } from '../../apps/notes/NoteEditor.jsx';
import shellEn from '../../assets/locales/en/shell.json';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); };
const wait = (ms) => new Promise((res) => setTimeout(res, ms));
const settle = async () => { await flush(); await wait(30); await flush(); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

const shellCatalog = lord.locale.catalog;
lord.locale.catalog = (lang, ns) => (lang === 'en' && ns === 'shell' ? JSON.stringify(shellEn) : shellCatalog(lang, ns));

const colors = { text: '#000', dim: '#666', heading: '#000', code: '#000', accent: '#00f', selection: '#ccf', caret: '#00f', popupBg: '#fff', popupText: '#000', border: '#ccc' };
const now = { body: '# New note\nbody ' };
function Note() {
  const [body, setBody] = useState(now.body);
  now.body = body;
  return h(rt.View, { lordWin: 'notesdemo', style: { width: 600, height: 400 } },
    h(NoteEditor, { value: body, onChange: setBody, colors, autoFocus: true }));
}
registerBuiltinApp({ id: 'notesdemo', Component: Note });
wm.open('notesdemo');
enableShellLayers();
rt.render(h(rt.View, { style: { width: 980, height: 900 } }, h(AppHost, { id: 'notesdemo', focused: true }), h(ClipboardPanel)));
await settle();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodeOf = (label) => { const raw = [...texts].find(([id, s]) => s === label && inTree(id))?.[0]; return raw ? parents.get(raw) : null; };
const click = async (id, button = 0) => { __lordEvent('down', id, 2, 2, button); __lordEvent('up', id, 2, 2, button); await settle(); };
const key = async (name, chr = '') => { __lordKey(0, 1, name, chr, (chr || name).toLowerCase(), 0); __lordKey(0, 0, name, '', '', 0); await settle(); };

await key('x', 'x');
check('the editor has the keys: a letter goes at the end of the body', now.body === '# New note\nbody x', JSON.stringify(now.body));

clipboard.set('uno');
await settle();
openClipboardPanel('full');
await settle();
check('the full panel shows', clipboardPanel.get() === 'full');
const row = nodeOf('uno');
check('its row of "uno"', !!row);
if (row) await click(row);                    // a click selects the row: the panel stays, with its Paste beside
check('a click on the row selects it and leaves the panel open (it pasted and closed, and the next click, meant for Paste, landed in Notes behind and moved its caret: NC-1)',
  clipboardPanel.get() === 'full' && now.body === '# New note\nbody x', `${clipboardPanel.get()} ${JSON.stringify(now.body)}`);
const paste = nodeOf('Paste');
check('its Paste button', !!paste);
if (paste) await click(paste);
await wait(50);
await settle();
check('the panel closed', !clipboardPanel.get());
check('"uno" is pasted at the caret', now.body === '# New note\nbody xuno', JSON.stringify(now.body));
await key('k', 'k');
check('what is typed next goes after it, not to the end of the first line (NC-1)', now.body === '# New note\nbody xunok', JSON.stringify(now.body));

clipboard.set('dos');
await settle();
openClipboardPanel('full');
await settle();
const row2 = nodeOf('dos');
if (row2) { __lordEvent('down', row2, 2, 2, 0); __lordEvent('up', row2, 2, 2, 0); __lordEvent('down', row2, 2, 2, 0); __lordEvent('up', row2, 2, 2, 0); }
await wait(50);
await settle();
check('a double click on a row pastes it and closes the panel', !clipboardPanel.get() && now.body === '# New note\nbody xunokdos', `${clipboardPanel.get()} ${JSON.stringify(now.body)}`);
await key('z', 'z');
check('and what is typed next goes after it', now.body === '# New note\nbody xunokdosz', JSON.stringify(now.body));
process.exit(0);
