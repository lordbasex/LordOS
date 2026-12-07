// watchdog_repaint_scene.mjs — builds the test bundle of tests/watchdog_repaint_headless.sh (not run by itself): the
// runtime as tools/build-theme.mjs bundles it (React with tools/react-stop-patch.mjs) under a small shell, a clock that
// counts every 100 ms and logs each commit ("SCENE clock <n>"). From 2 s in, every 4 s, a task that never ends starts
// in one place ("SCENE arm <where>"): a timer outside React, the clock's render, the commit's mutations (right after
// the clock's text changed on screen, a node placed before it), a layout effect, a passive effect. The watchdog stops
// each; the shell must go on drawing. Test only: the bundle goes to the folder given and is never shipped.
//   node server/tests/watchdog_repaint_scene.mjs OUT_DIR
import { fileURLToPath } from 'node:url';
import { build } from 'esbuild';
import fs from 'node:fs';
import path from 'node:path';
import { reactStopPlugin } from '../../tools/react-stop-patch.mjs';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
if (!process.argv[2]) { console.error('usage: watchdog_repaint_scene.mjs OUT_DIR'); process.exit(2); }
const outDir = path.resolve(process.argv[2]);

const SCENE = `
import React from 'react';
import * as rt from '@lordos/runtime';
const h = React.createElement;
const spin = () => { for (;;) {} };
globalThis.__arm = null;
const setText = lord.setText;
lord.setText = (id, t) => { setText(id, t); if (__arm === 'mutation' && /^clock /.test(t)) { __arm = null; spin(); } };
function Clock() {
  const [n, setN] = React.useState(0);
  React.useEffect(() => { const id = setInterval(() => setN((x) => x + 1), 100); return () => clearInterval(id); }, []);
  if (__arm === 'render' && n > 0) { __arm = null; spin(); }
  React.useLayoutEffect(() => { console.log('SCENE clock ' + n); if (__arm === 'layout') { __arm = null; spin(); } }, [n]);
  React.useEffect(() => { if (__arm === 'passive') { __arm = null; spin(); } }, [n]);
  return h(rt.View, { style: { width: 640, height: 480, backgroundColor: '#203040', padding: 20 } },
    n % 2 ? h(rt.View, { key: 'odd', style: { width: 40, height: 40, backgroundColor: '#e0a030' } }) : null,
    h(rt.Text, { style: { color: '#ffffff', fontSize: 48 } }, 'clock ' + n));
}
const STAGES = (globalThis.__stages || 'timer,render,mutation,layout,passive').split(',');
let i = 0;
function next() {
  if (i >= STAGES.length) { console.log('SCENE done'); return; }
  const where = STAGES[i++];
  console.log('SCENE arm ' + where);
  if (where === 'timer') setTimeout(spin, 0); else globalThis.__arm = where;
  setTimeout(next, 4000);
}
setTimeout(next, 2000);
setInterval(() => console.log('SCENE nodes ' + lord.stats().nodes), 1000);
rt.render(h(Clock));
`;

fs.mkdirSync(outDir, { recursive: true });
await build({
  stdin: { contents: SCENE, resolveDir: root, loader: 'js' },
  outfile: path.join(outDir, 'theme.bundle.js'),
  bundle: true, format: 'iife', target: 'es2020', minify: true, jsx: 'automatic',
  alias: { '@lordos/runtime': path.join(root, 'runtime', 'index.js'), '@lordos/sdk': path.join(root, 'sdk', 'index.js') },
  plugins: [reactStopPlugin],
  define: { 'process.env.NODE_ENV': '"production"' }, logLevel: 'warning',
});
console.log(`scene: ${path.join(outDir, 'theme.bundle.js')}`);
