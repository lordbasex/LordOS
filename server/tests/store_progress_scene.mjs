// store_progress_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): a package job's progress lines in the
// Store (#498). A 0.8.9 guest's desktop froze while it downloaded its update: every "progress download …" line drew the
// whole Store again, the sidebar and the Updates list with it. Now a line changes the progress box only: the Store's
// root (its sidebar, here a skin stub that counts its renders) is not drawn again for it. Prints "ok <name>" or "FAIL …".
import React from 'react';
import * as rt from '@lordos/runtime';
import { AppWindowContext } from '../../sdk/components.jsx';
import { registerAppSkins } from '../../sdk/index.js';
import Store from '../../apps/store/index.jsx';
import { debian } from '../../apps/store/debian.js';

const { parents, texts, removed } = globalThis.__lordTest;
const h = React.createElement;
const flush = async () => { for (let i = 0; i < 20; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 20)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);
const inTree = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return true; };
const shownLike = (re) => [...texts].some(([id, s]) => re.test(String(s)) && inTree(id));
globalThis.lord.getLayout = () => [0, 0, 1000, 650];
// the privileged helper: one request, answered by the lines this scene sends
const JOB = 77;
const sent = [];
globalThis.lord.admin = { available: () => true, request: (action, arg) => { sent.push(`${action} ${arg}`); return JOB; } };

// the package index: there, with nothing to upgrade (what else the Store reads of it: nothing)
globalThis.lord.pkg = new Proxy({ available: () => true, upgrades: () => [], lastUpdate: () => 0, rebootRequired: () => null, releaseNotes: () => '' },
  { get: (o, k) => (k in o ? o[k] : () => []) });

let roots = 0, model = null;
function Side({ model: m }) { roots++; model = m; return h(rt.View, { style: { height: 10 } }, h(rt.Text, null, 'stub-sidebar')); }
registerAppSkins({ store: { sidebar: Side } });
rt.render(h(rt.View, { style: { width: 1000, height: 650 } }, h(AppWindowContext.Provider, { value: { id: 'store-1', args: {} } }, h(Store))));
await flush();
model.actions.go('updates');
await flush();
check('the Updates page', model.page === 'updates', model.page);

const job = debian.installFile('/home/u/x.deb').catch(() => {});
await flush();
check('the job was asked for', sent.length === 1 && sent[0] === 'pkg-install-file /home/u/x.deb', JSON.stringify(sent));
const before = roots;
for (let i = 1; i <= 20; i++) {
  globalThis.__lordAdmin(JOB, 'LOG', `progress download ${i * 1000} 20000`);
  await flush();
}
check('20 progress lines: the Store itself is not drawn again', roots === before, `${roots - before} renders`);
check('… the progress box follows them', shownLike(/store\.phase\.download/), JSON.stringify([...texts.values()].filter((s) => /store\./.test(String(s))).slice(0, 20)));
for (let i = 0; i < 30; i++) globalThis.__lordAdmin(JOB, 'LOG', `Unpacking package-${i} (1.0) ...`);
await flush();
check("dpkg's lines: the Store itself is not drawn again", roots === before, `${roots - before} renders`);
globalThis.__lordAdmin(JOB, 'OK', '');
await job;
await flush();
check('the job ends: the Store reads its updates again', roots > before);
process.exit(0);
