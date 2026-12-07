// watchdog_stop_test.mjs — the shell goes on after the watchdog stopped a JavaScript task (server/src/wdog.h).
//
// 2026-12-06 (VM 146, a memory stall): the loop stalled for more than 10 s, the watchdog stopped the JavaScript task
// that was running, the loop answered again, and the desktop never drew anything new until the session restarted (the
// clock stood still). QuickJS's "interrupted" can't be caught: no catch and no finally of what was stopped ran, and
// React's scheduler kept "a task is running" for good. Now lord-server calls __lordStopped at the next tick
// (server/src/ui/js.c after_stop) and the runtime puts React back in order (runtime/index.js afterStop,
// tools/react-stop-patch.mjs).
//
// Here the runtime runs as the theme bundles it, after the real prelude (server/src/ui/js_prelude.h, read from the
// header), in a node:vm context with a `lord` that keeps the node tree the way lord-server does (destroy takes the
// children). The driver is lord-server's main loop: __lordTick until it returns a wait, __lordFrame when wanted, each
// as one evaluation with a time limit. Past it V8 ends the evaluation as QuickJS's interrupt does: not catchable, no
// finally runs. A task that never ends is started in each place: a timer outside React, a component's render, the
// commit's mutations (between two changes: one on screen, the next not), a layout effect and a passive effect. After
// each the clock must go on, on screen, and the screen must hold exactly the tree React has (nothing half-applied).
// The same with React as shipped (no patch) must stay stuck, so the test shows the bug it guards against.
// Also tools/react-stop-patch.mjs against the installed React (every name it uses found, and a build that would miss
// one fails). Run by tests/run_suites.sh.
import { createRequire } from 'node:module';
import path from 'node:path';
import fs from 'node:fs';
import vm from 'node:vm';
import { fileURLToPath, pathToFileURL } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, '..', '..');
const nodePaths = [path.join(root, 'node_modules'), ...(process.env.NODE_PATH || '').split(':').filter(Boolean)];
let esbuild = null;
for (const p of nodePaths) { try { esbuild = createRequire(path.join(p, 'x.js'))('esbuild'); break; } catch (e) { /* next */ } }
if (!esbuild) { console.log('skipped: needs node_modules (esbuild)'); process.exit(0); }
const P = await import(pathToFileURL(path.join(root, 'tools', 'react-stop-patch.mjs')).href);
const find = (rel) => { for (const p of nodePaths) { const f = path.join(p, rel); if (fs.existsSync(f)) return f; } return null; };

let bad = 0;
const check = (ok, what) => { if (!ok) bad++; console.log(`${ok ? '✓' : '✗'} ${what}`); };

// ---- the patch against the installed React ----
const schedSrc = fs.readFileSync(find('scheduler/cjs/scheduler.production.js'), 'utf8');
const recSrc = fs.readFileSync(find('react-reconciler/cjs/react-reconciler.production.js'), 'utf8');
check(/unstable_lordReset/.test(P.patchScheduler(schedSrc)), 'the scheduler gets unstable_lordReset');
check(/exports\.lordAbort = /.test(P.patchReconciler(recSrc)), 'react-reconciler gets lordAbort');
let threw = '';
try { P.patchReconciler(recSrc.replace(/\bisFlushingWork\b/g, 'isFlushingWork2')); } catch (e) { threw = e.message; }
check(/isFlushingWork not found/.test(threw), 'a React whose names changed fails the build, never a bundle without lordAbort');
threw = '';
try { P.patchScheduler(schedSrc.replace(/\bisMessageLoopRunning\b/g, 'running')); } catch (e) { threw = e.message; }
check(/isMessageLoopRunning not found/.test(threw), 'the same for the scheduler');

// ---- the prelude, as lord-server evaluates it ----
const header = fs.readFileSync(path.join(root, 'server', 'src', 'ui', 'js_prelude.h'), 'utf8');
const body = header.slice(header.indexOf('static const char prelude[] ='), header.lastIndexOf('";') + 2);
const prelude = body.split('\n').map((l) => l.match(/^\s*(?:static const char prelude\[\] =\s*)?"(.*)"\s*;?\s*$/)).filter(Boolean)
  .map((m) => JSON.parse(`"${m[1]}"`)).join('');
check(prelude.startsWith('(function(){') && prelude.includes('g.__lordTick'), 'the prelude is read from js_prelude.h');

// ---- the scene ----
// lord: the node tree as lord-server keeps it (ids, parents, children, text); destroy takes the children with it
const MOCK = `(() => {
  const nodes = new Map();
  let nextId = 1, rootId = 0, clock = 1000;
  const detach = (c) => { const n = nodes.get(c); if (!n || !n.parent) return; const p = nodes.get(n.parent); if (p) p.kids.splice(p.kids.indexOf(c), 1); n.parent = 0; };
  const destroy = (id) => { const n = nodes.get(id); if (!n) return; detach(id); for (const k of n.kids.slice()) destroy(k); nodes.delete(id); };
  globalThis.__log = [];
  globalThis.__arm = null;
  globalThis.__spin = () => { for (;;) {} };
  globalThis.lord = {
    screen: { width: 800, height: 600, displays: [], mirror: false }, version: 'test',
    now: () => clock, log: (s) => { __log.push(s); }, stats: () => ({}), getLayout: () => [0, 0, 0, 0],
    createNode: (type) => { const id = nextId++; nodes.set(id, { id, type, kids: [], parent: 0, text: '' }); return id; },
    setStyle() {}, setProp() {},
    setText: (id, t) => { const n = nodes.get(id); if (n) n.text = t; if (__arm === 'mutation' && /^clock /.test(t)) { __arm = null; __spin(); } },
    appendChild: (p, c) => { detach(c); nodes.get(p).kids.push(c); nodes.get(c).parent = p; },
    insertBefore: (p, c, b) => { detach(c); const a = nodes.get(p).kids; const i = a.indexOf(b); a.splice(i < 0 ? a.length : i, 0, c); nodes.get(c).parent = p; },
    removeChild: (p, c) => detach(c),
    destroy,
    setRoot: (id) => { rootId = id; },
  };
  globalThis.__setClock = (t) => { clock = t; };
  // the screen: every node under the root, as "id:type:text"
  globalThis.__screen = () => { const out = []; const walk = (id) => { const n = nodes.get(id); out.push(n.id + ':' + n.type + ':' + n.text); n.kids.forEach(walk); }; if (nodes.has(rootId)) walk(rootId); return out; };
  globalThis.__nodes = () => nodes.size;
})();`;

const SCENE = `
import React from 'react';
import * as rt from '@lordos/runtime';
const h = React.createElement;
function Clock() {
  const [n, setN] = React.useState(0);
  React.useEffect(() => { const id = setInterval(() => setN((x) => x + 1), 100); return () => clearInterval(id); }, []);
  if (__arm === 'render' && n > 0) { __arm = null; __spin(); }
  React.useLayoutEffect(() => { globalThis.__shown = n; if (__arm === 'layout') { __arm = null; __spin(); } }, [n]);
  React.useEffect(() => { if (__arm === 'passive') { __arm = null; __spin(); } }, [n]);
  // a node that comes and goes before the text: a commit places or deletes it first, then changes the text
  return h(rt.View, null, n % 2 ? h(rt.View, { key: 'odd' }, h(rt.View, null)) : null, h(rt.Text, null, 'clock ' + n));
}
globalThis.__armTimer = () => { setTimeout(__spin, 0); setTimeout(() => { globalThis.__afterSpin = true; }, 0); };
// the screen React believes in: each host node under the root and the layers, as "id:type:text"
globalThis.__react = () => {
  const out = [];
  const walk = (inst) => { out.push(inst.id + ':' + inst.type + ':' + (inst.type === 'raw' ? inst.text : '')); for (let c = inst.first; c; c = c.next) walk(c); };
  for (const r of rt.hostRoots()) for (let c = r.node.first; c; c = c.next) walk(c);
  return out;
};
rt.render(h(Clock));
`;

async function bundle(patched) {
  const r = await esbuild.build({
    stdin: { contents: SCENE, resolveDir: here, loader: 'js' }, bundle: true, write: false, format: 'iife',
    platform: 'browser', target: 'es2020', nodePaths, logLevel: 'error',
    alias: { '@lordos/runtime': path.join(root, 'runtime', 'index.js') }, define: { 'process.env.NODE_ENV': '"production"' },
    plugins: patched ? [P.reactStopPlugin] : [],
  });
  return r.outputFiles[0].text;
}

// lord-server's loop over one context: ticks, frames, and __lordStopped at the tick after a stop (js.c after_stop)
function session(code) {
  const ctx = vm.createContext({ console: { log() {}, error() {} } }, { microtaskMode: 'afterEvaluate' });
  vm.runInContext(MOCK, ctx);
  vm.runInContext(prelude, ctx);
  vm.runInContext(code, ctx, { timeout: 5000 });
  let clock = 1000, pending = false, stops = 0;
  const call = (src) => {
    try { return vm.runInContext(src, ctx, { timeout: 150 }); } catch (e) {
      if (e && e.code === 'ERR_SCRIPT_EXECUTION_TIMEOUT') { stops++; pending = true; return 0; }
      throw e;
    }
  };
  const step = (dt) => {
    clock += dt;
    vm.runInContext(`__setClock(${clock})`, ctx);
    if (pending) { pending = false; call('typeof __lordStopped === "function" && __lordStopped()'); }
    for (let i = 0; i < 64; i++) { const d = call(`__lordTick(${clock})`); if (pending) continue; if (d !== 0) break; }
    if (call('__lordWantsFrame()')) call(`__lordFrame(${clock})`);
  };
  const run = (ms) => { for (let t = 0; t < ms; t += 20) step(20); };
  const get = (src) => vm.runInContext(src, ctx);
  return { step, run, get, stops: () => stops };
}

const patchedCode = await bundle(true), plainCode = await bundle(false);
const clockOnScreen = (s) => { const t = s.get('__screen()').map((l) => l.split(':')[2]).find((x) => /^clock \d+$/.test(x)); return t ? +t.slice(6) : -1; };

for (const where of ['timer', 'render', 'mutation', 'layout', 'passive']) {
  for (const patched of [true, false]) {
    const s = session(patched ? patchedCode : plainCode);
    s.run(1000);
    const before = clockOnScreen(s);
    if (where === 'timer') s.get('__armTimer()'); else s.get(`__arm = ${JSON.stringify(where)}`);
    s.run(400);
    const stopped = s.stops();
    const at = clockOnScreen(s);
    s.run(1500);
    const after = clockOnScreen(s), shown = s.get('__shown');
    const screen = s.get('__screen()').slice(1).join(' '), react = s.get('__react()').join(' ');
    const tag = patched ? '' : ' (React as shipped)';
    if (patched) {
      check(stopped === 1 && before >= 5, `${where}: the task was stopped once (${stopped}), the clock ran before (${before})`);
      check(after >= at + 10, `${where}: the clock goes on after the stop (${at} -> ${after})`);
      check(after === shown, `${where}: the screen shows what React committed (clock ${after}, React ${shown})`);
      check(screen === react, `${where}: the screen holds exactly React's tree, nothing half-applied\n    screen ${screen}\n    react  ${react}`);
      const all = s.get('__nodes()'), shownNodes = s.get('__screen()').length;
      check(all === shownNodes, `${where}: no node left over off screen either (${all} made and alive, ${shownNodes} on screen)`);
      if (where === 'timer') check(s.get('globalThis.__afterSpin === true'), 'timer: the timer due after the stopped one still runs');
    } else if (where !== 'timer') {
      check(stopped === 1 && after <= at + 1, `${where}${tag}: stuck after the stop (${at} -> ${after}), the bug this guards against`);
    }
  }
}

console.log(`watchdog-stop: ${bad ? `${bad} failures` : 'all passed'}`);
process.exit(bad ? 1 : 0);
