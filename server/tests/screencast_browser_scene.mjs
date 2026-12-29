// screencast_browser_scene.mjs — builds the test bundle of tests/screencast_browser.py (not run by itself): the
// Workspaces desktop exactly as tools/build-theme.mjs builds it, plus a few lines that write to shell.log what
// lord-server tells the shell about shared screens, as it happens:
//   "SCENE cast <time ms> <portal-cast|portal-cast-gone|portal-casts> <json>"
//   "SCENE answer <time ms> <id> <json of what was chosen, or null>"
// Test only: the bundle goes to the folder given and is never shipped.
//   node server/tests/screencast_browser_scene.mjs OUT_DIR     (writes OUT_DIR/theme.bundle.js and theme.json)
import { build } from 'esbuild';
import { fileURLToPath } from 'node:url';
import fs from 'node:fs';
import path from 'node:path';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
if (!process.argv[2]) { console.error('usage: screencast_browser_scene.mjs OUT_DIR'); process.exit(2); }
const outDir = path.resolve(process.argv[2]);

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

const driver = `
const hw = globalThis.__lordHw;
globalThis.__lordHw = (kind, data) => {
  if (typeof kind === 'string' && kind.startsWith('portal-cast')) console.log('SCENE cast ' + Date.now() + ' ' + kind + ' ' + JSON.stringify(data));
  return hw(kind, data);
};
const cast = lord.portal.cast;
lord.portal.cast = (id, sources) => { console.log('SCENE answer ' + Date.now() + ' ' + id + ' ' + JSON.stringify(sources || null)); return cast.call(lord.portal, id, sources); };
// what the same click may do to Privacy's value for a program: a viewer may refuse, not allow
const may = lord.portal.castMay;
lord.portal.castMay = () => {
  const set = (v) => { try { return lord.perms.set('desktop:bench', 'screen', v); } catch (e) { return String(e.code || e.message || e); } };
  console.log('SCENE privacy ' + set('allow') + ' ' + set('ask') + ' ' + set('deny'));
  return may.call(lord.portal);
};
console.log('SCENE ready');
`;

fs.mkdirSync(outDir, { recursive: true });
await build({
  stdin: { contents: `import ${JSON.stringify(path.join(root, 'themes', 'workspaces', 'index.jsx'))};\n${driver}`, resolveDir: root, loader: 'js' },
  outfile: path.join(outDir, 'theme.bundle.js'), bundle: true, format: 'iife', target: 'es2020', minify: true, jsx: 'automatic',
  alias: { '@lordos/runtime': path.join(root, 'runtime', 'index.js'), '@lordos/sdk': path.join(root, 'sdk', 'index.js') },
  plugins: [appsPlugin], define: { 'process.env.NODE_ENV': '"production"' }, logLevel: 'warning',
});
fs.copyFileSync(path.join(root, 'themes', 'workspaces', 'theme.json'), path.join(outDir, 'theme.json'));
console.log(`scene bundle -> ${outDir}`);
