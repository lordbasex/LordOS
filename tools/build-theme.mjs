// Bundles a React theme (with the SDK and every app in apps/) into a single .js that
// lord-server loads with QuickJS.
// Usage: node tools/build-theme.mjs [theme ...]   (no arguments: every theme)
import { build } from 'esbuild';
import { fileURLToPath } from 'node:url';
import fs from 'node:fs';
import path from 'node:path';
import { writeManifest } from './code-manifest.mjs';
import { reactStopPlugin } from './react-stop-patch.mjs';

const root = path.dirname(path.dirname(fileURLToPath(import.meta.url)));

// LORD_SAFES_STANDIN=1: a developer's build where sdk/safestandin.js plays lord.safe (sdk/safe.js). It encrypts nothing;
// a normal build leaves the file out of every bundle. Never for a package.
const STANDIN = process.env.LORD_SAFES_STANDIN === '1';
if (STANDIN) console.warn('LORD_SAFES_STANDIN: this build has the safes stand-in, which encrypts nothing. Never ship it.');
const DEFINE = { 'process.env.NODE_ENV': '"production"', __LORD_SAFES_STANDIN__: String(STANDIN) };

// Virtual module '@lordos/apps': one entry per apps/<id>/manifest.json.
const appsPlugin = {
  name: 'lordos-apps',
  setup(b) {
    b.onResolve({ filter: /^@lordos\/apps$/ }, () => ({ path: 'apps', namespace: 'lordos-apps' }));
    b.onLoad({ filter: /.*/, namespace: 'lordos-apps' }, () => {
      const dir = path.join(root, 'apps');
      const ids = fs.readdirSync(dir).filter((d) => fs.existsSync(path.join(dir, d, 'manifest.json'))).sort();
      // every native app carries its own version (semver, apps/README.md), shown in the Store; apps may
      // move to repositories of their own and be versioned apart from LordOS
      for (const id of ids) {
        const v = JSON.parse(fs.readFileSync(path.join(dir, id, 'manifest.json'), 'utf8')).version;
        if (typeof v !== 'string' || !/^\d+\.\d+\.\d+(?:[-~][0-9A-Za-z.]+)?$/.test(v)) throw new Error(`apps/${id}/manifest.json: "version" must be semver (e.g. "0.8.5"), got ${JSON.stringify(v)}`);
      }
      const lines = ids.map((id, i) => {
        const base = path.join(dir, id);
        return `import * as A${i} from ${JSON.stringify(path.join(base, 'index.jsx'))};\n` +
               `import M${i} from ${JSON.stringify(path.join(base, 'manifest.json'))};`;
      });
      // "process": "isolated": a built-in app that runs as its own sandboxed process (its window in
      // the theme only starts it; see sdk/packages.js isolatedApp and buildSysApps below)
      const iso = ids.map((id) => JSON.parse(fs.readFileSync(path.join(dir, id, 'manifest.json'), 'utf8')).process === 'isolated');
      // every app in apps/ is a system app (system: true): part of LordOS, verified with it and never
      // removable from the Store (docs/SIGNING.md, "Verified system code")
      // an app that exports available() (apps/studio) is listed only where it returns true (sdk/windows.js listApps)
      const avail = ids.map((id) => /export\s+(?:const|function)\s+available\b/.test(fs.readFileSync(path.join(dir, id, 'index.jsx'), 'utf8')));
      const list = ids.map((_, i) => (iso[i]
        ? `{ ...M${i}, system: true, isolated: true, Component: isolatedApp(M${i}.id, A${i}.default), Icon: A${i}.Icon }`
        : `{ ...M${i}, system: true, Component: A${i}.default, Icon: A${i}.Icon${avail[i] ? `, available: A${i}.available` : ''} }`)).join(',\n  ');
      const head = iso.some(Boolean) ? `import { isolatedApp } from ${JSON.stringify(path.join(root, 'sdk', 'packages.js'))};\n` : '';
      return { contents: `${head}${lines.join('\n')}\nexport const apps = [\n  ${list}\n];\n`, resolveDir: root, loader: 'js' };
    });
  },
};

async function buildTheme(name) {
  const dir = path.join(root, 'themes', name);
  const t0 = Date.now();
  const result = await build({
    entryPoints: [path.join(dir, 'index.jsx')],
    outfile: path.join(dir, 'theme.bundle.js'),
    bundle: true,
    format: 'iife',
    target: 'es2020',
    // LORD_NOMINIFY=1: readable names in stacks and in server/tests/perf's render counts (a diagnosis build)
    minify: !process.env.LORD_NOMINIFY,
    jsx: 'automatic',
    alias: {
      '@lordos/runtime': path.join(root, 'runtime', 'index.js'),
      '@lordos/sdk': path.join(root, 'sdk', 'index.js'),
    },
    plugins: [appsPlugin, reactStopPlugin],   // React goes on after a task the watchdog stopped (react-stop-patch.mjs)
    define: DEFINE,
    metafile: true,
    logLevel: 'warning',
    // LORD_SOURCEMAP=1: theme.bundle.js.map next to it, for tools/stall-where.mjs (the stall detector's stacks). The
    // bundle's bytes are the same either way ('external' adds no comment to it), so a map made later from the same
    // sources fits a bundle already installed.
    sourcemap: process.env.LORD_SOURCEMAP ? 'external' : false,
  });
  const bytes = Object.entries(result.metafile.outputs).find(([k]) => k.endsWith('.js'))[1].bytes;
  console.log(`theme ${name}: ${(bytes / 1024).toFixed(0)} KB in ${Date.now() - t0} ms`);
}

const names = process.argv.slice(2);
// The «app host»: React + runtime + SDK (broker) + the app loader, for lord-server --app
// (see server/src/app/appclient.c). A single bundle in assets/app-host.bundle.js.
async function buildAppHost() {
  const t0 = Date.now();
  const result = await build({
    entryPoints: [path.join(root, 'runtime', 'app-host.js')],
    outfile: path.join(root, 'assets', 'app-host.bundle.js'),
    bundle: true, format: 'iife', target: 'es2020', minify: true, jsx: 'automatic',
    alias: { '@lordos/runtime': path.join(root, 'runtime', 'index.js'), '@lordos/sdk': path.join(root, 'sdk', 'index.js') },
    plugins: [reactStopPlugin],
    define: DEFINE, metafile: true, logLevel: 'warning',
  });
  const bytes = Object.values(result.metafile.outputs)[0].bytes;
  console.log(`app-host: ${(bytes / 1024).toFixed(0)} KB in ${Date.now() - t0} ms`);
}

// (0.8.9.6.2) The theme host: React + runtime + SDK + every app + the system layer, for a community theme's session
// (runtime/theme-host.js, sdk/themeapi.js; docs/THEMES-GUIDE.md "Community themes"). Strict mode for the whole bundle:
// none of LordOS's functions hands its realm's global object to a theme as `this`.
// React's elements recorded (runtime/react-made.cjs): the host guard refuses a host node whose element LordOS's code
// didn't make, so a forged one fails wherever it got in
const madePlugin = {
  name: 'lordos-react-made',
  setup(b) {
    const nm = path.join(root, 'node_modules', 'react');
    b.onResolve({ filter: /^react$/ }, () => ({ path: path.join(root, 'runtime', 'react-made.cjs') }));
    b.onResolve({ filter: /^react\/jsx-runtime$/ }, () => ({ path: path.join(root, 'runtime', 'react-made-jsx.cjs') }));
    b.onResolve({ filter: /^react-original$/ }, () => ({ path: path.join(nm, 'index.js') }));
    b.onResolve({ filter: /^react-original\/jsx-runtime$/ }, () => ({ path: path.join(nm, 'jsx-runtime.js') }));
  },
};
async function buildThemeHost() {
  const t0 = Date.now();
  const result = await build({
    entryPoints: [path.join(root, 'runtime', 'theme-host.js')],
    outfile: path.join(root, 'assets', 'theme-host.bundle.js'),
    bundle: true, format: 'iife', target: 'es2020', minify: !process.env.LORD_NOMINIFY, jsx: 'automatic',
    banner: { js: '"use strict";' },
    alias: { '@lordos/runtime': path.join(root, 'runtime', 'index.js'), '@lordos/sdk': path.join(root, 'sdk', 'index.js') },
    plugins: [appsPlugin, madePlugin, reactStopPlugin],
    define: DEFINE, metafile: true, logLevel: 'warning',
  });
  const bytes = Object.values(result.metafile.outputs).find((o) => o.bytes).bytes;
  console.log(`theme-host: ${(bytes / 1024).toFixed(0)} KB in ${Date.now() - t0} ms`);
}

// Built-in apps with "process": "isolated" (Passwords): their app.js for `lord-server --app <id>`,
// built like an .lpk (React and the SDK come from the app host), into assets/sysapps/<id>/.
// lord-server prefers this read-only system package over any user package with the same id.
async function buildSysApps() {
  const dir = path.join(root, 'apps');
  const sharedPlugin = {
    name: 'lordos-shared',
    setup(b) {
      b.onResolve({ filter: /^(react|react\/jsx-runtime|@lordos\/sdk|@lordos\/runtime)$/ }, (a) => ({ path: a.path, namespace: 'lordos-shared' }));
      b.onLoad({ filter: /.*/, namespace: 'lordos-shared' }, (a) => ({
        contents: `module.exports = globalThis.__lordos.require(${JSON.stringify(a.path)});`, loader: 'js',
      }));
    },
  };
  for (const id of fs.readdirSync(dir).sort()) {
    const mf = path.join(dir, id, 'manifest.json');
    if (!fs.existsSync(mf)) continue;
    const manifest = JSON.parse(fs.readFileSync(mf, 'utf8'));
    if (manifest.process !== 'isolated') continue;
    const t0 = Date.now();
    const out = path.join(root, 'assets', 'sysapps', id);
    fs.mkdirSync(out, { recursive: true });
    const result = await build({
      entryPoints: [path.join(dir, id, 'index.jsx')],
      bundle: true, write: false, format: 'iife', globalName: '__lordosApp', target: 'es2020', minify: true,
      jsx: 'automatic', plugins: [sharedPlugin], define: DEFINE, logLevel: 'warning',
    });
    fs.writeFileSync(path.join(out, 'app.js'), result.outputFiles[0].contents);
    fs.writeFileSync(path.join(out, 'manifest.json'), `${JSON.stringify(manifest, null, 2)}\n`);
    // the app process reads the texts of its own namespace from the package (lord.locale.catalog)
    for (const lang of fs.readdirSync(path.join(root, 'assets', 'locales'))) {
      const src = path.join(root, 'assets', 'locales', lang, `${id}.json`);
      if (!fs.existsSync(src)) continue;
      fs.mkdirSync(path.join(out, 'locales'), { recursive: true });
      fs.copyFileSync(src, path.join(out, 'locales', `${lang}.json`));
    }
    console.log(`system app ${id}: ${(result.outputFiles[0].contents.length / 1024).toFixed(0)} KB in ${Date.now() - t0} ms`);
  }
}

const all = fs.readdirSync(path.join(root, 'themes'))
  .filter((d) => fs.existsSync(path.join(root, 'themes', d, 'index.jsx')));
// a theme that left the tree (0.8.9.6.3: Celeste, a community theme now) leaves its git-ignored bundle behind in a
// checkout: removed, with the folder when nothing else is in it, so neither the code manifest nor the .deb sees it
for (const d of fs.readdirSync(path.join(root, 'themes'))) {
  const dir = path.join(root, 'themes', d);
  if (!fs.statSync(dir).isDirectory() || fs.existsSync(path.join(dir, 'index.jsx')) || fs.existsSync(path.join(dir, 'theme.json'))) continue;
  for (const f of ['theme.bundle.js', 'theme.bundle.js.map']) fs.rmSync(path.join(dir, f), { force: true });
  try { if (!fs.readdirSync(dir).length) fs.rmdirSync(dir); } catch { /* not empty */ }
  console.log(`themes/${d}: not a theme any more; its old bundle was removed`);
}
for (const name of (names.length ? names : all).filter((n) => n !== 'app-host' && n !== 'sysapps' && n !== 'theme-host')) await buildTheme(name);
if (!names.length || names.includes('app-host')) await buildAppHost();
if (!names.length || names.includes('theme-host')) await buildThemeHost();
if (!names.length || names.includes('sysapps')) await buildSysApps();
// the verified-code manifest of what was just built (unsigned: a development build until
// tools/release/sign-code.sh signs it on the maintainer's machine)
const cm = writeManifest(root);
const cmPkgs = Object.entries(cm.packages || {}).map(([p, v]) => `, code-manifest.d/${p}.json: ${v.files} files`).join('');
console.log(`code-manifest.json: ${cm.files} files${cmPkgs}${cm.changed ? '' : ' (unchanged)'}`);
