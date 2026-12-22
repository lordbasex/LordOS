// databases_carry_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): a Databases connection form with
// edits across a live change of language (the TL-1 follow-up of QA Round 15). The theme's LocaleRoot remounts every
// window on a change of language: the form came back as the favorite was saved, its edits gone and no longer counted
// as unsaved. Now the form is kept in memory just before (onBeforeThemeSwitch, which carryAcrossRemount runs) and put
// back once (apps/databases/connect.jsx). Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { LocaleRoot } from '../../sdk/index.js';
import { locale } from '../../sdk/i18n.js';
import { Connect } from '../../apps/databases/connect.jsx';
import { databasesUnsaved } from '../../apps/databases/unsaved.js';

const { styles, texts, parents, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
globalThis.lord.getLayout = () => [0, 0, 1000, 700];
const favs = { version: 1, groups: [], favorites: [{ id: 'tienda', name: 'Tienda', type: 'tcp', host: 'db1.example', port: 3306, user: 'ana', tls: { mode: 'preferred' } }] };
globalThis.lord.sql = new Proxy({ available: () => true, favorites: () => JSON.stringify(favs), saveFavorites: () => true, favoritesPath: () => '/tmp/x' },
  { get: (o, k) => (k in o ? o[k] : () => undefined) });

const setKey = (k) => { const [lang, region] = k.split('|'); locale.set({ lang, region }); };
setKey('es|ES');
rt.render(h(LocaleRoot, null, h(rt.View, { style: { width: 1000, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: 'databases', args: {}, focused: true } }, h(Connect, { onConnected: () => {} })))));
await flush();

const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shown = () => [...texts].filter(([id]) => inTree(id)).map(([, x]) => String(x)).join('\n');
// the host field (its text: the second one, after the sidebar's line), a press in it, then a few letters at its end
const hostNode = () => parents.get([...texts].filter(([id, x]) => inTree(id) && x === 'db1.example').pop()?.[0]);
check('the favorite is in the form', !!hostNode(), shown().slice(0, 300));
if (hostNode()) {
  __lordEvent('down', hostNode(), 990, 5, 0); __lordEvent('up', hostNode(), 990, 5, 0); await flush();
  __lordKey(0, 1, 'End', '', 'end', 0); __lordKey(0, 0, 'End', '', '', 0); await flush();
  for (const ch of '.ar') { __lordKey(0, 1, ch, ch, ch, 0); __lordKey(0, 0, ch, '', '', 0); await flush(); }
}
check('edited: the form shows it and counts as unsaved', shown().includes('db1.example.ar') && databasesUnsaved(), shown().slice(0, 300));

setKey('en|US');
await flush();
check('after the remount: the edit is still in the form', shown().includes('db1.example.ar'), shown().slice(0, 300));
check('after the remount: still unsaved', databasesUnsaved());
for (const k of ['es|ES', 'en|US']) { setKey(k); await flush(); }
check('after three remounts: still there and unsaved', shown().includes('db1.example.ar') && databasesUnsaved());
process.exit(0);
