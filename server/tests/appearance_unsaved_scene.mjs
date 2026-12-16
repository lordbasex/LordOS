// appearance_unsaved_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): (QA Round 12 TL-1) Settings →
// Appearance asks before a theme switch would lose unsaved work. With an open app holding work that can't be carried
// (themes.unsavedWork() not empty), Apply opens "Unsaved changes in open apps" listing that app and switches nothing;
// Cancel closes it; Switch anyway is destructive, final (handsFinal) and person-only (handsDeny), and switches with
// { discard: true }. With nothing unsaved, Apply switches at once. The stub lord has no catalogs: texts are their keys.
// Prints "ok <name>" or "FAIL <name> <detail>".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { registerAppSkins, themes } from '../../sdk/index.js';
import Settings from '../../apps/settings/index.jsx';
import { enableShellLayers } from '../../sdk/layers.js';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const nodes = (label) => [...texts].filter(([id, s]) => s === label && inTree(id)).map(([id]) => id);
const count = (label) => nodes(label).length;
const click = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const dbl = async (id) => { __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); __lordEvent('down', id, 2, 2, 0); __lordEvent('up', id, 2, 2, 0); await flush(); };
const clickText = async (s, done, k = 0) => { const all = nodes(s); let n = all[k < 0 ? all.length + k : k]; for (let i = 0; n && i < 6 && !done(); i++, n = parents.get(n)) await click(n); };

const used = [];
// the props the runtime sets on nodes (handsFinal, handsDeny)
const props = new Map();
const realSetProp = lord.setProp;
lord.setProp = (id, k, v) => { props.set(`${id}:${k}`, v); return typeof realSetProp === 'function' ? realSetProp(id, k, v) : undefined; };
lord.themes = {
  list: () => [
    { id: 'default', current: true, meta: JSON.stringify({ name: 'Flow', author: 'LordOS' }) },
    { id: 'classic', current: false, meta: JSON.stringify({ name: 'Classic', author: 'LordOS' }) },
  ],
  use: (id) => { used.push(id); return true; }, catalog: () => null, catalogRefresh: () => undefined, info: () => null,
};
let agent = false;
lord.hands = { injecting: () => agent };

const errs = [];
const ce = console.error;
console.error = (...a) => { errs.push(a.map(String).join(' ').slice(0, 400)); ce(...a); };
let model = null;
registerAppSkins({ settings: { sidebar: ({ model: m }) => { model = m; return null; }, home: () => null } });
// outside a window host (no overlayHost) a WindowSheet goes to the modal layer
enableShellLayers();
rt.render(h(rt.View, { style: { width: 1100, height: 700 } },
  h(AppWindowContext.Provider, { value: { id: null, args: {} } }, h(Settings))));
await flush();
model.actions.open('appearance');
await flush();

const APPLY = 'settings.appearance.apply', TITLE = 'settings.appearance.unsaved.title', SWITCH = 'settings.appearance.unsaved.switch', CANCEL = 'shell.dialog.cancel';
let unsaved = [{ app: 'photos', name: 'Photos', count: 1 }, { app: 'pdf', name: 'PDF Viewer', count: 1 }];
themes.unsavedWork = () => unsaved;
const opts = [];
const realUse = themes.use;
themes.use = (id, o) => { opts.push(o || null); return realUse.call(themes, id, o); };
const kids = (p) => [...parents].filter(([c, q]) => q === p && inTree(c)).map(([c]) => c);
let picture = 0;
{
  let root = nodes('Classic').slice(-1)[0];
  for (let up = 0; up < 6 && !picture; up++) {
    root = parents.get(root);
    for (const k of kids(root)) { await click(k); if (count(APPLY) > 0) { picture = k; break; } }
  }
}
check('a style picked', picture > 0);
await clickText(APPLY, () => count(TITLE) > 0, -1);
check('Apply with unsaved work: the dialog asks', count(TITLE) === 1, String(count(TITLE)));
check('it lists the apps', count('Photos') === 1 && count('PDF Viewer') === 1, `${count('Photos')} ${count('PDF Viewer')}`);
check('nothing switched yet', used.length === 0, used.join());
await clickText(CANCEL, () => count(TITLE) === 0, -1);
check('Cancel closes it and switches nothing', count(TITLE) === 0 && used.length === 0, `${count(TITLE)} ${used.join()}`);
await clickText(APPLY, () => count(TITLE) > 0, -1);
check('Apply again: asked again', count(TITLE) === 1);
// Switch anyway: the button node (the text's nearest ancestor with handsFinal) is final, inside a person-only dialog
const btnOf = (id) => { for (let n = id; n; n = parents.get(n)) if (props.has(`${n}:handsFinal`)) return n; return 0; };
const btn = btnOf(nodes(SWITCH)[0]);
check('Switch anyway is final for Hands', btn && props.get(`${btn}:handsFinal`) === true, String(btn && props.get(`${btn}:handsFinal`)));
let denied = false;
for (let n = btn; n; n = parents.get(n)) if (props.get(`${n}:handsDeny`)) denied = true;
check('the dialog is person-only (handsDeny)', denied);
await clickText(SWITCH, () => used.length > 0, 0);
check('Switch anyway switches', used.join() === 'classic', used.join());
check('…with discard', JSON.stringify(opts[opts.length - 1]) === '{"discard":true}', JSON.stringify(opts));
check('the dialog is gone', count(TITLE) === 0);
// nothing unsaved: Apply switches at once, no dialog
used.length = 0;
unsaved = [];
await new Promise((res) => setTimeout(res, 50));
await clickText(APPLY, () => used.length > 0, -1);
check('nothing unsaved: Apply switches at once', used.join() === 'classic' && count(TITLE) === 0, `${used.join()} ${count(TITLE)}`);
check('no React errors', !errs.length, JSON.stringify(errs.slice(0, 2)));
process.exit(0);
