// droidplace_scene.mjs — builds the test bundle of tests/droidplace_headless.sh (not run by itself): the default theme
// (Lord Flow) exactly as tools/build-theme.mjs builds it, plus a driver in the same module instances that logs to
// shell.log (SCENE lines) every frame a Linux window gets, with lord.now(), so the script can tell where a new Android
// app's window (tests/droidplace_client.c) was placed and when. Test only: never shipped.
//   node server/tests/droidplace_scene.mjs OUT_DIR [THEME]     (writes OUT_DIR/theme.bundle.js and theme.json)
import { build } from 'esbuild';
import { fileURLToPath } from 'node:url';
import fs from 'node:fs';
import path from 'node:path';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
const outDir = path.resolve(process.argv[2] || '');
if (!process.argv[2]) { console.error('usage: droidplace_scene.mjs OUT_DIR [THEME]'); process.exit(2); }

// the same virtual '@lordos/apps' module as tools/build-theme.mjs
const appsPlugin = {
  name: 'lordos-apps',
  setup(b) {
    b.onResolve({ filter: /^@lordos\/apps$/ }, () => ({ path: 'apps', namespace: 'lordos-apps' }));
    b.onLoad({ filter: /.*/, namespace: 'lordos-apps' }, () => {
      const dir = path.join(root, 'apps');
      const ids = fs.readdirSync(dir).filter((d) => fs.existsSync(path.join(dir, d, 'manifest.json'))).sort();
      const lines = ids.map((id, i) => `import * as A${i} from ${JSON.stringify(path.join(dir, id, 'index.jsx'))};\n` +
        `import M${i} from ${JSON.stringify(path.join(dir, id, 'manifest.json'))};`);
      const iso = ids.map((id) => JSON.parse(fs.readFileSync(path.join(dir, id, 'manifest.json'), 'utf8')).process === 'isolated');
      const list = ids.map((_, i) => (iso[i]
        ? `{ ...M${i}, system: true, isolated: true, Component: isolatedApp(M${i}.id, A${i}.default), Icon: A${i}.Icon }`
        : `{ ...M${i}, system: true, Component: A${i}.default, Icon: A${i}.Icon }`)).join(',\n  ');
      const head = iso.some(Boolean) ? `import { isolatedApp } from ${JSON.stringify(path.join(root, 'sdk', 'packages.js'))};\n` : '';
      return { contents: `${head}${lines.join('\n')}\nexport const apps = [\n  ${list}\n];\n`, resolveDir: root, loader: 'js' };
    });
  },
};

const theme = process.argv[3] || 'default';
const P = (f) => JSON.stringify(path.join(root, f));
const driver = `
import { windows, screenDisplays, workAreaOf } from ${P('sdk/index.js')};
import { switcherState } from ${P('sdk/appswitcher.jsx')};
const log = (s) => console.log('SCENE ' + s);
const fr = (w) => [w.x, w.y, w.w, w.h].map(Math.round).join(',');
let last = {}, count = -1;
windows.subscribe(() => {
  // how many Linux windows are open, said at each change (case 9 waits for it instead of sleeping)
  const n = windows.get().filter((w) => String(w.id).startsWith('linux')).length;
  if (n !== count) { count = n; log('count ' + n); }
  for (const w of windows.get()) {
    if (!String(w.id).startsWith('linux')) continue;
    const k = fr(w) + ' max=' + (w.maximized ? 1 : 0);
    if (last[w.id] !== k) { last[w.id] = k; log('win ' + w.id + ' app=' + (w.args?.appId || '') + ' t=' + Math.round(lord.now()) + ' rect=' + k); }
  }
});
// two windows of waydroid.org.example.switch: the app switcher opens on them for 2.5 s, with a live card (a <Surface> of
// the frame's size) for each window, as Alt+Tab shows them
let switched = false;
windows.subscribe(() => {
  const mine = windows.get().filter((w) => w.args?.appId === 'waydroid.org.example.switch');
  if (switched || mine.length < 2) return;
  switched = true;
  setTimeout(() => {
    const list = windows.get().filter((w) => w.args?.appId === 'waydroid.org.example.switch');
    switcherState.set({ items: [{ key: 'switch', name: 'Switch', win: list[0].id, Icon: () => null, windows: list }], index: 0, pick: 0, hold: false });
    log('switcher open ' + list.length);
    setTimeout(() => { switcherState.set(null); log('switcher closed'); }, 2500);
  }, 600);
});
setTimeout(() => { const d = screenDisplays()[0]; const a = workAreaOf(d); log('ready area=' + [a.x, a.y, a.w, a.h].map(Math.round).join(',')); }, 3000);
`;

fs.mkdirSync(outDir, { recursive: true });
await build({
  stdin: { contents: `import ${JSON.stringify(path.join(root, 'themes', theme, 'index.jsx'))};\n${driver}`, resolveDir: root, loader: 'js' },
  outfile: path.join(outDir, 'theme.bundle.js'), bundle: true, format: 'iife', target: 'es2020', minify: true, jsx: 'automatic',
  alias: { '@lordos/runtime': path.join(root, 'runtime', 'index.js'), '@lordos/sdk': path.join(root, 'sdk', 'index.js') },
  plugins: [appsPlugin], define: { 'process.env.NODE_ENV': '"production"' }, logLevel: 'warning',
});
fs.copyFileSync(path.join(root, 'themes', theme, 'theme.json'), path.join(outDir, 'theme.json'));
console.log(`scene bundle -> ${outDir}`);
