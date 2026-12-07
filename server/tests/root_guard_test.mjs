// root_guard_test.mjs — runtime/index.js render(): an error no boundary catches no longer leaves the desktop empty.
//
// 2026-12-06 (the maintainer's computer, GNOME Web QA with Hands): something in the shell threw, React 19 unmounted
// the whole root, every display went black while lord-server's loop, the apps and Hands ran on (so the watchdog,
// which watches the loop, rightly said nothing), and only a reset brought the desktop back. Now the root has a
// boundary (ShellGuard, runtime/rootguard.js): a LordOS theme is mounted again after a wait that grows while it keeps
// failing, a community theme goes to its error handler (lord.themes.fail) as before, and the log says what was thrown
// and where. The runtime is bundled with esbuild as the theme is (with a recording `lord`) and driven in node.
// Also the pure policy (retryDelay, nextFailures, describeThrown, shortStack). Run by tests/run_suites.sh.
import { createRequire } from 'node:module';
import { spawnSync } from 'node:child_process';
import path from 'node:path';
import { fileURLToPath, pathToFileURL } from 'node:url';
import { mkdtempSync, writeFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, '..', '..');
const nodePaths = [path.join(root, 'node_modules'), ...(process.env.NODE_PATH || '').split(':').filter(Boolean)];
let esbuild = null;
for (const p of nodePaths) { try { esbuild = createRequire(path.join(p, 'x.js'))('esbuild'); break; } catch (e) { /* next */ } }
if (!esbuild) { console.log('skipped: needs node_modules (esbuild)'); process.exit(0); }

let bad = 0;
const check = (ok, what) => { if (!ok) bad++; console.log(`${ok ? '✓' : '✗'} ${what}`); };

// ---- the policy ----
const G = await import(pathToFileURL(path.join(root, 'runtime', 'rootguard.js')).href);
check(G.retryDelay(1) === 50 && G.retryDelay(2) === 1000 && G.retryDelay(3) === 5000 && G.retryDelay(4) === 30000 && G.retryDelay(99) === 30000,
  'retryDelay: 50 ms, 1 s, 5 s, then 30 s for good');
check(G.nextFailures(0, 0, 10) === 1 && G.nextFailures(2, 1000, 2000) === 3 && G.nextFailures(5, 0, G.ROOT_STABLE_MS + 1) === 1,
  'nextFailures: counts in a row, back to 1 after a stable minute');
check(/undefined was thrown/.test(G.describeThrown(undefined)), 'describeThrown(undefined) says so');
check(G.describeThrown(new TypeError('x is not a function')).startsWith('TypeError: x is not a function'), 'describeThrown(TypeError) keeps name and message');
check(/Error: \(no message\)/.test(G.describeThrown(new Error(''))), 'describeThrown(Error without message) is not empty');
check(G.describeThrown(null) === 'null was thrown' && /an empty string/.test(G.describeThrown('')), 'describeThrown(null, "")');
check(G.describeThrown({ a: 1 }) === '{"a":1}', 'describeThrown(plain object) as JSON');
const cyc = {}; cyc.self = cyc;
check(G.describeThrown(cyc) === '[object Object]', 'describeThrown(cyclic object) does not throw');
check(G.shortStack({ componentStack: '\n    at Bad (theme.bundle.js:8:1)\n    at Shell (theme.bundle.js:9:2)\n' }) === '    at Bad (theme.bundle.js:8:1)\n    at Shell (theme.bundle.js:9:2)',
  'shortStack keeps React\'s component stack, one frame a line');
check(G.shortStack(undefined) === '' && G.shortStack({}) === '', 'shortStack without info is empty');

// ---- the runtime, as the theme bundles it ----
const MOCK = `globalThis.__lordTest = (() => {
  const kids = new Map(), parent = new Map();
  let nextId = 1, rootId = 0;
  const detach = (c) => { const p = parent.get(c); if (p !== undefined) { const a = kids.get(p); a.splice(a.indexOf(c), 1); parent.delete(c); } };
  globalThis.lord = {
    screen: { width: 1920, height: 1080, displays: [], mirror: false },
    version: 'test', now: () => 0, stats: () => ({}), getLayout: () => [0, 0, 0, 0],
    createNode: () => { const id = nextId++; kids.set(id, []); return id; },
    setStyle() {}, setProp() {}, setText() {},
    appendChild: (p, c) => { detach(c); kids.get(p).push(c); parent.set(c, p); },
    insertBefore: (p, c, b) => { detach(c); const a = kids.get(p); const i = a.indexOf(b); a.splice(i < 0 ? a.length : i, 0, c); parent.set(c, p); },
    removeChild: (p, c) => { if (parent.get(c) === p) detach(c); },
    destroy() {},
    setRoot: (id) => { rootId = id; },
  };
  const count = (id) => (kids.get(id) || []).reduce((n, c) => n + 1 + count(c), 0);
  return { nodes: () => count(rootId) };
})();`;

const SCENE = `
import React from 'react';
import * as rt from '@lordos/runtime';
const h = React.createElement;
const errors = [];
console.error = (...a) => errors.push(a.join(' '));
let throwNext = 0, throwValue;
function Bad() { if (throwNext > 0) { throwNext--; throw throwValue; } return h(rt.View, null, h(rt.Text, null, 'ok')); }
let bump = null;
function Shell() { const [n, setN] = React.useState(0); bump = () => setN((x) => x + 1); return h(rt.View, null, h(rt.View, null, h(Bad, { n })), h(rt.View, null)); }
const wait = (ms) => new Promise((r) => setTimeout(r, ms));
const out = {};
export async function run(mode) {
  if (mode === 'community') rt.setRootErrorHandler((e) => { out.handler = String(e?.message || e); });
  rt.render(h(Shell));
  await wait(30);
  out.before = __lordTest.nodes();
  // it throws on every render (React retries a failed render before it gives up on the tree), until the bug "goes
  // away" 20 ms later (the state that made it throw changed), except in 'always'
  throwNext = 1e9;
  throwValue = mode === 'community' ? new Error('theme bug') : undefined;
  bump();
  await wait(20);
  out.during = __lordTest.nodes();
  if (mode !== 'always') throwNext = 0;
  await wait(mode === 'always' ? 1400 : 400);
  out.after = __lordTest.nodes();
  out.errors = errors.slice();
  return out;
}
`;

const dir = mkdtempSync(path.join(tmpdir(), 'lord-root-guard-'));
try {
  const built = await esbuild.build({
    stdin: { contents: SCENE, resolveDir: here, loader: 'js' }, bundle: true, write: false, format: 'esm',
    platform: 'node', target: 'es2022', nodePaths, logLevel: 'error',
    alias: { '@lordos/runtime': path.join(root, 'runtime', 'index.js') }, define: { 'process.env.NODE_ENV': '"production"' },
    banner: { js: MOCK },
  });
  // each case in a node of its own: the runtime and its `lord` are globals, and a guard's timer outlives a case
  const scene = path.join(dir, 'scene.mjs');
  writeFileSync(scene, built.outputFiles[0].contents);
  const runs = {};
  for (const mode of ['once', 'always', 'community']) {
    const main = path.join(dir, `${mode}.mjs`);
    writeFileSync(main, `import { run } from ${JSON.stringify(pathToFileURL(scene).href)};\n`
      + `run(${JSON.stringify(mode)}).then((o) => { process.stdout.write(JSON.stringify(o)); process.exit(0); });\n`);
    const r = spawnSync(process.execPath, [main], { encoding: 'utf8', timeout: 30000 });
    if (r.status !== 0) { console.log(`✗ ${mode}: node failed\n${r.stderr}`); bad++; runs[mode] = { errors: [] }; continue; }
    runs[mode] = JSON.parse(r.stdout);
    if (process.env.V) console.log(mode, JSON.stringify(runs[mode], null, 1));
  }
  const o = runs.once;
  check(o.before > 0, `the shell is mounted (${o.before} nodes)`);
  check(o.during === 0, 'right after the error the tree is gone (what the maintainer saw, black)');
  check(o.after === o.before, `then it is mounted again by itself (${o.after} of ${o.before} nodes)`);
  const line = o.errors.find((l) => l.startsWith('react: the shell failed'));
  check(!!line, 'the failure is logged as the shell\'s');
  check(!!line && /undefined was thrown/.test(line), 'the log says what was thrown even when it is undefined');
  check(!!line && /at Bad/.test(line), 'the log has React\'s component stack (at Bad …)');
  check(!o.errors.some((l) => /react \(error\):\s*$/.test(l)), 'no empty "react (error): " line');

  const a = runs.always;
  const tries = a.errors.filter((l) => l.startsWith('react: the shell failed')).length;
  check(tries >= 2 && tries <= 3, `a tree that throws every time is retried with a growing wait, not in a loop (${tries} tries in 1.4 s)`);
  check(a.errors.some((l) => /\(2 in a row\) and is mounted again in 1000 ms/.test(l)), 'the second failure waits 1 s');

  const cm = runs.community;
  check(cm.handler === 'theme bug', 'a community theme still goes to its error handler (lord.themes.fail)');
  check(cm.after === 0, 'and is not mounted again by the runtime (lord-server takes it off)');
  check(cm.errors.some((l) => l.startsWith('react: the theme failed and is taken off: Error: theme bug')), 'logged as taken off');
} finally {
  rmSync(dir, { recursive: true, force: true });
}
console.log(`root-guard: ${bad ? `${bad} failures` : 'all passed'}`);
process.exit(bad ? 1 : 0);
