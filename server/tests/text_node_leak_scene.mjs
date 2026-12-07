// text_node_leak_scene.mjs OUT_DIR — builds the theme bundles tests/text_node_leak_headless.sh runs in a headless
// lord-server: the runtime as the themes bundle it (tools/react-stop-patch.mjs too) and a scene that takes texts out
// by themselves, CYCLES times: a lone text in a parent that stays, a count, a list of strings, a portal's text in a
// layer; then TCYCLES transitions cut by a click and done again (runtime/index.js dropUnplaced). It logs lord.stats().nodes, lord-server's own count of live nodes, before and after the cycles:
// "LEAK nodes before=B after=A cycles=N", then "LEAK done". OUT_DIR/fixed is the runtime as it is, OUT_DIR/unfixed
// the runtime without runtime/index.js removeHost's destroy of a text (the leak this guards against).
import { fileURLToPath, pathToFileURL } from 'node:url';
import { build } from 'esbuild';
import fs from 'node:fs';
import path from 'node:path';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
if (!process.argv[2]) { console.error('usage: text_node_leak_scene.mjs OUT_DIR'); process.exit(2); }
const outDir = path.resolve(process.argv[2]);
const { reactStopPlugin } = await import(pathToFileURL(path.join(root, 'tools', 'react-stop-patch.mjs')).href);
const CYCLES = +(process.env.CYCLES || 500), TCYCLES = +(process.env.TCYCLES || 100);

const SCENE = `
import React from 'react';
import * as rt from '@lordos/runtime';
const h = React.createElement;
let bump = null, startBig = null;
let on = false, n = 0;
// a row that takes 3 ms to render: React's scheduler yields between rows, and a click meanwhile cuts the transition
function Row({ k, big }) { const end = lord.now() + 3; while (lord.now() < end) { /* busy */ } return h(rt.View, null, 'row ', k, ' ', big); }
function Scene() {
  const [, set] = React.useState(0);
  const [big, setBig] = React.useState(0);
  bump = () => set((x) => x + 1);
  startBig = (v) => React.startTransition(() => setBig(v));
  return h(rt.View, { style: { width: 400, height: 300, backgroundColor: '#123' } },
    h(rt.View, null, big ? Array.from({ length: 8 }, (_, k) => h(Row, { key: k, k, big })) : null),
    h(rt.Text, { style: { color: '#fff', fontSize: 14 } }, 'count ', on ? n : null, on ? ' busy' : null),
    h(rt.View, null, on ? ['a', 'b', 'c ' + n] : null, h(rt.View, { style: { height: 10 } })),
    on ? rt.createPortal(h(rt.Text, null, 'over ', n), rt.layerContainer(40)) : null,
    on ? rt.createPortal('alone ' + n, rt.layerContainer(40)) : null,
    'stays');
}
// a click (lord-server's __lordEvent at React's discrete priority) that changes the count during a transition
let urgent = false;
rt.addListener('pointerlock', () => { if (urgent) { urgent = false; n++; bump(); } });
const click = () => { urgent = true; globalThis.__lordEvent('lockend', 0, 0, 0, 0); };
rt.render(h(Scene));
const nodes = () => lord.stats().nodes;
const toggle = (k) => { on = !on; n = k; bump(); };
let before = 0, i = 0;
const step = () => {
  if (i === 0) { before = nodes(); }
  // the last deletion's passive phase (detachDeletedInstance) runs after its commit: count once it has
  if (i >= ${CYCLES * 2}) { setTimeout(cut, 50); return; }
  toggle(i++);
  setTimeout(step, 4);
};
// then transitions cut by a click and done again: the nodes of the renders React throws away are destroyed
let t = 0;
const cut = () => {
  if (t >= ${TCYCLES}) {
    setTimeout(() => {
      console.log('LEAK nodes before=' + before + ' after=' + nodes() + ' cycles=${CYCLES} transitions=${TCYCLES} unplaced=' + (rt.hostCounts ? rt.hostCounts.unplaced : -1));
      console.log('LEAK done');
    }, 300);
    return;
  }
  startBig(++t);
  setTimeout(click, 6);
  setTimeout(() => { startBig(0); setTimeout(cut, 40); }, 80);
};
// a few cycles first, so what is made once (the layer, the fonts' first use) is made before counting
let warm = 0;
const warmUp = () => { if (warm >= 6) { setTimeout(step, 200); return; } toggle(warm++); setTimeout(warmUp, 20); };
setTimeout(warmUp, 1500);
`;

const unfixed = {
  name: 'unfixed-runtime',
  setup(b) {
    b.onLoad({ filter: /runtime[\\/]index\.js$/ }, (a) => {
      const s = fs.readFileSync(a.path, 'utf8');
      const fix = "if (child.type === 'raw') { child.deleted = true; lord.destroy(child.id); removed.delete(child); }";
      if (!s.includes(fix)) throw new Error('text_node_leak_scene: the fix in runtime/index.js removeHost changed, update the scene');
      return { contents: s.replace(fix, "if (child.type === 'raw') removed.delete(child);"), loader: 'js', resolveDir: path.dirname(a.path) };
    });
  },
};

for (const kind of ['fixed', 'unfixed']) {
  const dir = path.join(outDir, kind);
  fs.mkdirSync(dir, { recursive: true });
  await build({
    stdin: { contents: SCENE, resolveDir: root, loader: 'js' },
    outfile: path.join(dir, 'theme.bundle.js'), bundle: true, format: 'iife', target: 'es2020', minify: false,
    alias: { '@lordos/runtime': path.join(root, 'runtime', 'index.js') },
    plugins: kind === 'fixed' ? [reactStopPlugin] : [reactStopPlugin, unfixed],
    define: { 'process.env.NODE_ENV': '"production"' }, logLevel: 'error',
  });
  fs.copyFileSync(path.join(root, 'themes', 'default', 'theme.json'), path.join(dir, 'theme.json'));
}
console.log(`text-node-leak scene bundles -> ${outDir}`);
