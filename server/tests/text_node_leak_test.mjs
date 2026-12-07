// text_node_leak_test.mjs — a text React takes out by itself is destroyed in lord-server, once (runtime/index.js removeHost).
//
// React 19 calls the host's detachDeletedInstance for host components only, never for text instances. A text taken out
// by itself from a parent that stays ({busy && 'Saving…'}, a portal's text, a list of strings) was detached in
// lord-server and never destroyed: one node more each time, for the whole session (found 2026-12-06 with the watchdog's
// repaint bug). lord-server also gives a destroyed node's id to the next node made, so a node destroyed twice can take
// another one with it: nothing may be destroyed twice either.
//
// Here the runtime runs as the theme bundles it (with tools/react-stop-patch.mjs), after the real prelude, in a node:vm
// context with a `lord` that keeps the node tree as lord-server does (destroy takes the children), driven the way
// lord-server's loop drives it (as in tests/watchdog_stop_test.mjs). Each case runs many add/remove cycles; after them
// the nodes alive must be exactly those on screen, as many as before the cycles, the screen exactly the tree React has,
// and no lord.* call may have reached a node already destroyed. The cases: a lone text in a parent that stays, a list of
// texts, text and an element in turn, a whole subtree with its texts, a portal's text into a layer and into a View,
// Suspense hiding and showing a text (and a hidden one deleted), the ShellGuard's remount after a render error, and the
// watchdog stopping a commit right after a text was taken out. Twice: with ids never reused (a call on a destroyed
// node is seen) and with lord-server's own reuse of the lowest free id. And the runtime without the fix must show the
// leak, so the test shows the bug it guards against. Run by tests/run_suites.sh. LEAK_ONLY=<case> runs one case,
// LEAK_DEBUG=1 prints what the runtime logs.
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

let bad = 0;
const check = (ok, what) => { if (!ok) bad++; console.log(`${ok ? '✓' : '✗'} ${what}`); };

const header = fs.readFileSync(path.join(root, 'server', 'src', 'ui', 'js_prelude.h'), 'utf8');
const body = header.slice(header.indexOf('static const char prelude[] ='), header.lastIndexOf('";') + 2);
const prelude = body.split('\n').map((l) => l.match(/^\s*(?:static const char prelude\[\] =\s*)?"(.*)"\s*;?\s*$/)).filter(Boolean)
  .map((m) => JSON.parse(`"${m[1]}"`)).join('');

// lord: the node tree as lord-server keeps it. REUSE: the lowest free id, as node_new does (server/src/ui/node.c);
// otherwise ids only grow, and any call that names a destroyed node is counted in __dead.
const mock = (reuse) => `(() => {
  const nodes = new Map();
  let nextId = 1, rootId = 0, clock = 1000;
  globalThis.__dead = [];
  globalThis.__arm = null;
  globalThis.__spin = () => { for (;;) {} };
  const live = (id, what) => { const n = nodes.get(id); if (!n) __dead.push(what + ' ' + id); return n; };
  const detach = (c) => { const n = nodes.get(c); if (!n || !n.parent) return; const p = nodes.get(n.parent); if (p) p.kids.splice(p.kids.indexOf(c), 1); n.parent = 0; };
  const destroy = (id) => { const n = nodes.get(id); if (!n) return; detach(id); for (const k of n.kids.slice()) destroy(k); nodes.delete(id); };
  const newId = () => { if (!${reuse}) return nextId++; let id = 1; while (nodes.has(id)) id++; return id; };
  globalThis.lord = {
    screen: { width: 800, height: 600, displays: [], mirror: false }, version: 'test',
    now: () => clock, log: (s) => __say(s), stats: () => ({ nodes: nodes.size }), getLayout: () => [0, 0, 0, 0],
    createNode: (type) => { const id = newId(); nodes.set(id, { id, type, kids: [], parent: 0, text: '' }); return id; },
    setStyle: (id) => { live(id, 'setStyle'); }, setProp: (id) => { live(id, 'setProp'); },
    setText: (id, t) => { const n = live(id, 'setText'); if (n) n.text = t; },
    appendChild: (p, c) => { if (!live(p, 'appendChild parent') || !live(c, 'appendChild')) return; detach(c); nodes.get(p).kids.push(c); nodes.get(c).parent = p; },
    insertBefore: (p, c, b) => { if (!live(p, 'insertBefore parent') || !live(c, 'insertBefore')) return; detach(c); const a = nodes.get(p).kids; const i = a.indexOf(b); a.splice(i < 0 ? a.length : i, 0, c); nodes.get(c).parent = p; },
    removeChild: (p, c) => { const n = live(c, 'removeChild'); if (n && n.type === 'raw' && __arm === 'remove-text') { detach(c); __arm = null; __spin(); } detach(c); },
    destroy: (id) => { live(id, 'destroy'); destroy(id); },
    setRoot: (id) => { rootId = id; },
  };
  globalThis.__setClock = (t) => { clock = t; };
  globalThis.__screen = () => { const out = []; const walk = (id) => { const n = nodes.get(id); out.push(n.id + ':' + n.type + ':' + n.text); n.kids.forEach(walk); }; if (nodes.has(rootId)) walk(rootId); return out; };
  globalThis.__nodes = () => nodes.size;
})();`;

const SCENE = `
import React from 'react';
import * as rt from '@lordos/runtime';
const h = React.createElement;
const S = globalThis.__s = { mode: 'lone', on: false, n: 0, boom: false };
let wait = null, release = null;
const suspend = () => { wait = new Promise((r) => { release = r; }); };
globalThis.__suspend = (on) => { if (on) suspend(); else if (release) { const r = release; wait = null; release = null; r(); } };
function Slow() { if (wait) throw wait; return 'loaded'; }
function Boom() { if (S.boom) throw new Error('boom'); return null; }
function Holder() {
  const ref = React.useRef(null);
  const [, again] = React.useState(0);
  React.useLayoutEffect(() => { if (ref.current) again(1); }, []);
  return h(rt.View, { ref }, S.on && ref.current ? rt.createPortal('in a view ' + S.n, ref.current) : null);
}
function Scene() {
  const [, set] = React.useState(0);
  globalThis.__bump = () => set((x) => x + 1);
  const { mode, on, n } = S;
  let kids;
  if (mode === 'lone') kids = h(rt.View, null, on ? 'busy' : null, h(rt.View, null), on ? n : null);
  else if (mode === 'list') kids = h(rt.View, null, on ? ['a', 'b', 'c ' + n] : null, h(rt.View, null));
  else if (mode === 'swap') kids = h(rt.View, null, on ? 'text ' + n : h(rt.View, null));
  else if (mode === 'subtree') kids = h(rt.View, null, on ? h(rt.View, null, 'x', h(rt.Text, null, 'y ', n), h(rt.View, null, 'z')) : null);
  else if (mode === 'layer') kids = h(rt.View, null, on ? rt.createPortal(['over', ' ' + n], rt.layerContainer(40)) : null);
  else if (mode === 'view-portal') kids = h(Holder);
  else if (mode === 'suspense') kids = h(rt.View, null, on ? h(React.Suspense, { fallback: 'wait' }, 'before ', h(Slow), h(rt.View, null, 'inside')) : null);
  else if (mode === 'guard') kids = h(rt.View, null, 'top', h(Boom), on ? 'more' : null);
  return h(rt.View, null, kids, 'stays');
}
globalThis.__react = () => {
  const out = [];
  const walk = (inst) => { out.push(inst.id + ':' + inst.type + ':' + (inst.type === 'raw' ? inst.text : '')); for (let c = inst.first; c; c = c.next) walk(c); };
  for (const r of rt.hostRoots()) { if (r.z) out.push(r.node.id + ':view:'); for (let c = r.node.first; c; c = c.next) walk(c); }
  return out;
};
globalThis.__recoveries = () => JSON.stringify(rt.stopRecoveries);
rt.render(h(Scene));
`;

// the runtime as it was: a text React takes out alone is only detached
const unfixed = {
  name: 'unfixed-runtime',
  setup(b) {
    b.onLoad({ filter: /runtime[\\/]index\.js$/ }, (a) => {
      const s = fs.readFileSync(a.path, 'utf8');
      const fix = "if (child.type === 'raw') { child.deleted = true; lord.destroy(child.id); removed.delete(child); }";
      if (!s.includes(fix)) throw new Error('text_node_leak_test: the fix in runtime/index.js removeHost changed, update the test');
      return { contents: s.replace(fix, "if (child.type === 'raw') removed.delete(child);"), loader: 'js', resolveDir: path.dirname(a.path) };
    });
  },
};
async function bundle(fixed) {
  const r = await esbuild.build({
    stdin: { contents: SCENE, resolveDir: here, loader: 'js' }, bundle: true, write: false, format: 'iife',
    platform: 'browser', target: 'es2020', nodePaths, logLevel: 'error',
    alias: { '@lordos/runtime': path.join(root, 'runtime', 'index.js') }, define: { 'process.env.NODE_ENV': '"production"' },
    plugins: fixed ? [P.reactStopPlugin] : [P.reactStopPlugin, unfixed],
  });
  return r.outputFiles[0].text;
}

function session(code, reuse) {
  const say = process.env.LEAK_DEBUG ? (...a) => console.log('  [vm]', ...a) : () => {};
  const ctx = vm.createContext({ console: { log: say, error: say }, __say: say }, { microtaskMode: 'afterEvaluate' });
  vm.runInContext(mock(reuse), ctx);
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
  const set = (src) => { get(`${src}; __bump()`); run(60); };
  return { run, get, set, stops: () => stops };
}

const CYCLES = 200;
// mode → how one add/remove cycle is driven (and how many cycles: the ShellGuard waits longer after each failure)
const CASES = {
  lone: { what: 'a lone text in a parent that stays' },
  list: { what: 'a list of texts' },
  swap: { what: 'a text and an element in turn' },
  subtree: { what: 'a whole subtree with its texts' },
  layer: { what: 'a portal\'s texts in a layer' },
  'view-portal': { what: 'a portal\'s text in a View' },
  suspense: {
    what: 'Suspense hiding and showing its texts, and deleted while hidden',
    cycle: (s, i) => {
      s.set(`__s.on = true; __s.n = ${i}`);
      s.get('__suspend(true); __bump()'); s.run(60);
      if (i % 2) { s.get('__suspend(false)'); s.run(60); s.set('__s.on = false'); } else { s.set('__s.on = false'); s.get('__suspend(false)'); s.run(60); }
    },
  },
  guard: {
    what: 'the shell mounted again after a render error', cycles: 3,
    // the wait grows with each failure in a row (runtime/rootguard.js: 50 ms, 1 s, 5 s, then 30 s)
    cycle: (s) => { s.set('__s.on = true'); s.get('__s.boom = true; __bump()'); s.run(20); s.get('__s.boom = false'); s.run(31000); s.set('__s.on = false'); },
  },
  watchdog: {
    what: 'the watchdog stopping a commit right after a text was taken out', cycles: 20, mode: 'lone',
    cycle: (s, i) => { s.set(`__s.on = true; __s.n = ${i}`); s.get('__arm = "remove-text"'); s.set('__s.on = false'); s.run(200); },
  },
};
const plain = (s, i) => { s.set(`__s.on = true; __s.n = ${i}`); s.set('__s.on = false'); };

const fixedCode = await bundle(true), unfixedCode = await bundle(false);
for (const reuse of [false, true]) {
  if (process.env.LEAK_ONLY && reuse) continue;
  const tag = reuse ? ' (ids reused)' : '';
  for (const [name, c] of Object.entries(CASES)) {
    if (process.env.LEAK_ONLY && name !== process.env.LEAK_ONLY) continue;
    const s = session(fixedCode, reuse);
    s.run(200);
    s.set(`__s.mode = ${JSON.stringify(c.mode || name)}`);
    (c.cycle || plain)(s, 0);
    const before = s.get('__nodes()');
    const cycles = c.cycles || CYCLES;
    for (let i = 1; i <= cycles; i++) (c.cycle || plain)(s, i);
    s.run(500);
    const after = s.get('__nodes()'), shown = s.get('__screen()').length;
    const screen = s.get('__screen()').slice(1).join(' '), react = s.get('__react()').join(' ');
    const dead = s.get('__dead.slice()');
    check(after === before, `${name}: ${c.what}${tag}: ${before} nodes before ${cycles} cycles, ${after} after`);
    check(after === shown, `${name}${tag}: every node alive is on screen (${after} alive, ${shown} on screen)`);
    check(screen === react, `${name}${tag}: the screen holds exactly React's tree\n    screen ${screen}\n    react  ${react}`);
    if (!reuse) check(dead.length === 0, `${name}: no lord.* call on a destroyed node (${dead.slice(0, 4).join(', ') || 'none'})`);
    if (name === 'watchdog') check(s.stops() === cycles + 1 && /"commit":[1-9]/.test(s.get('__recoveries()')), `watchdog${tag}: every cycle was stopped in a commit (${s.stops()} stops, ${s.get('__recoveries()')})`);
    if (name === 'guard') check(s.get('__screen()').some((l) => l.endsWith(':top')), `guard${tag}: the shell is back after each error`);
  }
}

// the control: the runtime without the fix leaks a node per text taken out alone
{
  const s = session(unfixedCode, false);
  s.run(200);
  s.set('__s.mode = "lone"');
  plain(s, 0);
  const before = s.get('__nodes()');
  for (let i = 1; i <= CYCLES; i++) plain(s, i);
  const after = s.get('__nodes()');
  check(after >= before + 2 * CYCLES, `lone (the runtime as it was): ${before} nodes before, ${after} after, the leak this guards against`);
}

console.log(`text-node-leak: ${bad ? `${bad} failures` : 'all passed'}`);
process.exit(bad ? 1 : 0);
