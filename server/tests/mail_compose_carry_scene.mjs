// mail_compose_carry_scene.mjs — a scene of tests/textfield_menu_test.mjs (not run by itself): a compose window's text
// across a live change of language (the TL-1 follow-up of QA Round 15). Mail runs as an isolated app, whose host
// (runtime/app-host.js) remounts the app on a change of language as the theme's LocaleRoot does: the compose window
// started again from its arguments and what was typed since was gone from it. Now it hands its state over
// (wm.setUnsavedWork carry, as a copy Mail offers after a crash) through the same carryAcrossRemount the host calls,
// and takes it back once. Drawn here under the theme's LocaleRoot (the same remount and the same carry), in the rich
// text editor and in plain text. Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { LocaleRoot, locale } from '@lordos/sdk';        // first: its stubs before any SDK module (the scene's _sdk.js)
import { AppWindowContext } from '../../sdk/components.jsx';
import { unsavedWorkOf } from '../../sdk/windows.js';
import { enableShellLayers } from '../../sdk/layers.js';
import { Compose } from '../../apps/mail/Compose.jsx';
import { setMailPref } from '../../apps/mail/prefs.js';

const { texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 30)); for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); };
const sleep = (ms) => new Promise((res) => setTimeout(res, ms));
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const setKey = (k) => { const [lang, region] = k.split('|'); locale.set({ lang, region }); };

enableShellLayers();
let n = 0;
for (const fmt of ['rich', 'plain']) {
  const TAG = `cuerpo${fmt}`;
  const WIN = `mail#c${++n}`;
  setMailPref('compose', fmt);
  setKey('es|ES');
  await flush();
  rt.render(h(LocaleRoot, { key: n }, h(rt.View, { style: { width: 1000, height: 700 } },
    h(AppWindowContext.Provider, { value: { id: WIN, args: {}, focused: true } },
      h(Compose, { draft: { acct: 'w1', kind: 'new', noSignature: true, body: `Hola ${TAG}` } })))));
  await flush(); await flush();
  // a press in the body, then a word typed at its end
  const bodyNode = () => parents.get([...texts].find(([id, x]) => inTree(id) && String(x).includes(TAG))?.[0]);
  await sleep(450);
  __lordEvent('down', bodyNode(), 900, 1, 0); await flush(); __lordEvent('up', bodyNode(), 900, 1, 0); await flush();
  __lordKey(0, 1, 'End', '', 'end', 0); __lordKey(0, 0, 'End', '', '', 0); await flush();
  for (const ch of ' nuevo') { __lordKey(0, 1, ch === ' ' ? 'space' : ch, ch, ch, 0); __lordKey(0, 0, ch, '', '', 0); await flush(); }
  const hooks = () => unsavedWorkOf(WIN);
  const carried = () => { const c = hooks()?.carry?.(); return c ? JSON.stringify(c) : ''; };
  const name = fmt === 'rich' ? 'rich text' : 'plain text';
  check(`${name}: typed, unsaved`, !!hooks()?.dirty?.(), carried());
  check(`${name}: typed, the carry holds the new words`, carried().includes('nuevo'), carried().slice(0, 400));
  setKey('en|US');
  await flush(); await flush();
  const shown = () => [...texts].filter(([id]) => inTree(id)).map(([, x]) => String(x)).join('\n');
  check(`${name}: after the remount, the body shows the new words`, shown().includes(`${TAG} nuevo`), shown().slice(0, 400));
  check(`${name}: after the remount, still unsaved`, !!hooks()?.dirty?.());
  for (const k of ['es|ES', 'en|US']) { setKey(k); await flush(); await flush(); }
  check(`${name}: after three remounts, still there and unsaved`, shown().includes(`${TAG} nuevo`) && !!hooks()?.dirty?.(), carried().slice(0, 400));
}
setMailPref('compose', 'rich');
process.exit(0);
