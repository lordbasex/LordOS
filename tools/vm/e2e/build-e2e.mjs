// build-e2e.mjs — test-only theme bundle for Machines' end-to-end bench (tools/vm/e2e/README.md), the approach of the
// Cloud bench (branch cloud-e2e, tools/cloud/e2e): the default theme exactly as tools/build-theme.mjs builds it, plus
// driver.js (same module instances of the SDK), with machines/probe.js first (the node tree by text, for clicks by
// name). Writes themes/default/theme.vm-e2e.bundle.js and code-manifest.vm-e2e.json (git-ignored; never shipped), or with
// --out FILE only that bundle, anywhere (the Machines harness, machines/mh.py: a development build loads a theme outside
// the LordOS folder unchecked, so nothing in the tree is replaced).
//   node tools/vm/e2e/build-e2e.mjs [--out FILE] [--themes default,classic]
import { build } from 'esbuild';
import { fileURLToPath } from 'node:url';
import fs from 'node:fs';
import { createHash } from 'node:crypto';
import path from 'node:path';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../../..');

// the same virtual '@lordos/apps' module as tools/build-theme.mjs
const appsPlugin = {
  name: 'lordos-apps',
  setup(b) {
    b.onResolve({ filter: /^@lordos\/apps$/ }, () => ({ path: 'apps', namespace: 'lordos-apps' }));
    b.onLoad({ filter: /.*/, namespace: 'lordos-apps' }, () => {
      const dir = path.join(root, 'apps');
      const ids = fs.readdirSync(dir).filter((d) => fs.existsSync(path.join(dir, d, 'manifest.json'))).sort();
      const lines = ids.map((id, i) => {
        const base = path.join(dir, id);
        return `import * as A${i} from ${JSON.stringify(path.join(base, 'index.jsx'))};\n` +
               `import M${i} from ${JSON.stringify(path.join(base, 'manifest.json'))};`;
      });
      const iso = ids.map((id) => JSON.parse(fs.readFileSync(path.join(dir, id, 'manifest.json'), 'utf8')).process === 'isolated');
      const list = ids.map((_, i) => (iso[i]
        ? `{ ...M${i}, system: true, isolated: true, Component: isolatedApp(M${i}.id, A${i}.default), Icon: A${i}.Icon }`
        : `{ ...M${i}, system: true, Component: A${i}.default, Icon: A${i}.Icon }`)).join(',\n  ');
      const head = iso.some(Boolean) ? `import { isolatedApp } from ${JSON.stringify(path.join(root, 'sdk', 'packages.js'))};\n` : '';
      return { contents: `${head}${lines.join('\n')}\nexport const apps = [\n  ${list}\n];\n`, resolveDir: root, loader: 'js' };
    });
  },
};

let theme = 'default';
const entry = {
  name: 'e2e-entry',
  setup(b) {
    b.onResolve({ filter: /^e2e-entry$/ }, () => ({ path: 'e2e', namespace: 'e2e-entry' }));
    b.onLoad({ filter: /.*/, namespace: 'e2e-entry' }, () => ({
      contents: `import ${JSON.stringify(path.join(root, 'tools/vm/e2e/machines/probe.js'))};\nimport ${JSON.stringify(path.join(root, `themes/${theme}/index.jsx`))};\nimport ${JSON.stringify(path.join(root, 'tools/vm/e2e/driver.js'))};\n`,
      resolveDir: root, loader: 'js',
    }));
  },
};

const oi = process.argv.indexOf('--out');
const custom = oi > 0 && process.argv[oi + 1] ? path.resolve(process.argv[oi + 1]) : null;
const one = async (out) => {
  const t0 = Date.now();
  await build({
    entryPoints: ['e2e-entry'], outfile: out, bundle: true, format: 'iife', target: 'es2020', minify: true, jsx: 'automatic',
    alias: { '@lordos/runtime': path.join(root, 'runtime', 'index.js'), '@lordos/sdk': path.join(root, 'sdk', 'index.js') },
    plugins: [entry, appsPlugin], define: { 'process.env.NODE_ENV': '"production"' }, logLevel: 'warning',
  });
  console.log(`e2e theme: ${(fs.statSync(out).size / 1024).toFixed(0)} KB in ${Date.now() - t0} ms -> ${custom || path.relative(root, out)}`);
};
if (custom) { await one(custom); process.exit(0); }
// lord-server loads only code listed in code-manifest.json (docs/SIGNING.md): session.sh install puts this bundle in
// place of themes/default/theme.bundle.js in /opt/lordos-e2e and this manifest (the same, with that one entry changed)
// in place of code-manifest.json. The bench's copy is unsigned, like any development checkout. --themes default,classic: the
// driver in each (a bench that changes the style, server/tests/safe_marker_e2e.sh); each needs its bundle put in place.
const ti = process.argv.indexOf('--themes');
const THEMES = 'code-manifest.d/lordos-themes.json';        // the official styles' own manifest (the lordos-themes package)
const man = Object.fromEntries(['code-manifest.json', THEMES].map((f) => [f, fs.readFileSync(path.join(root, f), 'utf8')]));
for (theme of (ti > 0 ? process.argv[ti + 1] : 'default').split(',')) {
  if (!/^[a-z0-9-]+$/.test(theme)) throw new Error(`theme ${theme}`);
  const out = path.join(root, `themes/${theme}/theme.vm-e2e.bundle.js`), line = new RegExp(`\\{ "path": "themes/${theme}/theme\\.bundle\\.js", "size": \\d+, "sha256": "[0-9a-f]+" \\}`);
  await one(out);
  const data = fs.readFileSync(out), f = Object.keys(man).find((k) => line.test(man[k]));
  if (!f) throw new Error(`${theme} is in no manifest`);
  man[f] = man[f].replace(line, `{ "path": "themes/${theme}/theme.bundle.js", "size": ${data.length}, "sha256": "${createHash('sha256').update(data).digest('hex')}" }`);
}
fs.writeFileSync(path.join(root, 'themes/default/code-manifest.vm-e2e.json'), man['code-manifest.json']);
if (ti > 0) fs.writeFileSync(path.join(root, 'themes/classic/code-manifest.vm-e2e.json'), man[THEMES]);      // goes in the place of THEMES
