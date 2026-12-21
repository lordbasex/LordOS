// editor_locale_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): the Text Editor's unsaved text across a
// live change of language (QA Round 15, TL-1 check). The SDK's LocaleRoot keys the whole interface on the language and
// the region, so a change remounts every window; the Editor keeps its tabs in React state and came back with one empty
// "Untitled", its unsaved text gone and no "Save changes?" sheet at the close. The windows' carried states
// (wm.setUnsavedWork carry, sdk/themecarrymodel.js) are now kept in memory across that remount (sdk/index.js
// carryAcrossRemount), as a theme switch keeps them on the disk. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { unsavedWorkOf } from '../../sdk/windows.js';
import { LocaleRoot } from '../../sdk/index.js';
import { locale } from '../../sdk/i18n.js';
import Editor from '../../apps/editor/index.jsx';

const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
globalThis.lord.getLayout = () => [0, 0, 900, 600];
globalThis.lord.fs = new Proxy({ home: () => '/home/test' }, { get: (o, k) => (k in o ? o[k] : () => undefined) });

// the window's id as wm.open gives it; focused, so the editor takes the keys
const WIN = 'editor';
// the SDK's own root (startShell draws the theme inside it); its layers draw nothing in this stub
const setKey = (k) => { const [lang, region] = k.split('|'); locale.set({ lang, region }); };
setKey('es|ES');
rt.render(h(LocaleRoot, null, h(rt.View, { style: { width: 900, height: 600 } },
  h(AppWindowContext.Provider, { value: { id: WIN, args: {}, focused: true } }, h(Editor)))));
await flush();

const typeText = async (s) => { for (const ch of s) { __lordKey(0, 1, ch, ch, ch, 0); __lordKey(0, 0, ch, '', '', 0); } await flush(); };
await typeText('texto r15');
const hooks = () => unsavedWorkOf(WIN);
const carried = () => { const c = hooks()?.carry?.(); return c ? JSON.stringify(c) : ''; };
check('typed: the tab is unsaved', !!hooks()?.dirty?.(), carried());
check('typed: the carry holds the text', carried().includes('texto r15'), carried());

// the language changes: LocaleRoot asks the windows for their states, then remounts
setKey('en|US');
await flush();
check('after the remount: still unsaved', !!hooks()?.dirty?.(), carried());
check('after the remount: the text is there', carried().includes('texto r15'), carried());

// twice more (back to Spanish, then English again): never lost on a later round either
for (const k of ['es|ES', 'en|US']) {
  setKey(k);
  await flush();
}
check('after three remounts: still unsaved with its text', !!hooks()?.dirty?.() && carried().includes('texto r15'), carried());

// the same language again draws nothing anew: the window keeps its tab (and its text) as it is
locale.set({ lang: 'en', region: 'US' });
await flush();
check('the same language: the tab stays as it is', !!hooks()?.dirty?.() && carried().includes('texto r15'), carried());
process.exit(0);
