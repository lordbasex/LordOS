// store_progress_scene.mjs — a scene of tests/menubar_test.mjs (not run by itself): a package job's progress lines in the
// Store (#498). A 0.8.9 guest's desktop froze while it downloaded its update: every "progress download …" line drew the
// whole Store again, the sidebar and the Updates list with it. Now a line changes the progress box only: the Store's
// root (its sidebar, here a skin stub that counts its renders) is not drawn again for it. Prints "ok <name>" or "FAIL …".
import { readFileSync, readdirSync } from 'node:fs';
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
await new Promise((res) => setTimeout(res, 150));
check('20 progress lines: the Store itself is not drawn again', roots === before, `${roots - before} renders`);
check('… the progress box follows them', shownLike(/store\.phase\.download/), JSON.stringify([...texts.values()].filter((s) => /store\./.test(String(s))).slice(0, 20)));
check('a download says nothing about restarting', !shownLike(/store\.job\.keepOn/));
let changes = 0;
const off = debian.state.subscribe(() => { changes++; });
for (let i = 0; i < 30; i++) globalThis.__lordAdmin(JOB, 'LOG', `Unpacking package-${i} (1.0) ...`);
await new Promise((res) => setTimeout(res, 200));
await flush();
check('30 lines in a burst: the box changes once or twice, with the last ones', changes >= 1 && changes <= 2 && shownLike(/package-29/) && !shownLike(/package-20 /), `${changes} changes`);
check("dpkg's lines: the Store itself is not drawn again", roots === before, `${roots - before} renders`);
globalThis.__lordAdmin(JOB, 'LOG', 'progress unpack 3 9');
await new Promise((res) => setTimeout(res, 200));
await flush();
check('while dpkg works the box says not to restart', shownLike(/store\.job\.keepOn/));
changes = 0;
globalThis.__lordAdmin(JOB, 'LOG', 'Setting up package-29 (1.0) ...');
globalThis.__lordAdmin(JOB, 'OK', '');
await job;
await new Promise((res) => setTimeout(res, 200));
check('the end is one change, and no late line brings the box back', changes === 1 && debian.state.get().job === null, `${changes} changes`);
off();
await flush();
check('the job ends: the Store reads its updates again', roots > before);

// Every page: none reads the whole job state but the progress box (0.8.10.3: Installed, the sections' Settings, the
// suggestions, an AI app's page and Flathub's still did, so there each line drew the page again: 13 s of stalls).
const dir = `${process.cwd()}/../apps/store/`;
const whole = readdirSync(dir).filter((f) => /\.jsx?$/.test(f)).flatMap((f) => [...readFileSync(dir + f, 'utf8').matchAll(/^.*useStore\((?:debian\.state|deb\.state|state)\).*$/gm)].map((m) => `${f}: ${m[0].trim()}`));
check('only the progress box subscribes to the whole job state', whole.length === 1 && /^debian\.js: const \{ job, msg \}/.test(whole[0]), whole.join(' | '));

// which package brought an app: dpkg's lists are read on a worker first, never on the interface's thread
let asked = 0, warm = 0;
globalThis.lord.pkg.ownerOfApp = () => { asked++; return { name: 'vlc', essential: false }; };
globalThis.lord.pkg.warmOwnersAsync = () => { warm++; return 901; };
const vlc = { kind: 'linux', desktopId: 'vlc', id: 'linux:vlc' };
check('an app\'s package is not looked up before the worker read the lists', debian.canRemove(vlc) === false && asked === 0 && warm === 1, `${asked} ${warm}`);
debian.canRemove(vlc);
check('… asked once', warm === 1);
globalThis.__lordFsReply(901, '{}');
await flush();
check('… and answered after', debian.canRemove(vlc) === true && asked === 1, `${asked}`);
process.exit(0);
