// imager_desktop_test.mjs — the desktop LordOS Imager's window (desktop/imager) is apps/imager over its own small SDK
// (web/sdk.jsx), platform (web/platform.js) and catalogs. Nothing else builds it between releases, so a name apps/imager
// took from @lordos/sdk and the small one lacks went unseen from 26 November to 25 December 2026: here it is a failure.
// Bundled with esbuild by build-web.mjs's own rules, without desktop/imager/node_modules (React and Tauri stay outside).
import { createRequire } from 'node:module';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
const esbuild = createRequire(path.join(root, 'node_modules/x.js'))('esbuild');
const web = path.join(root, 'desktop/imager/web'), appDir = path.join(root, 'apps/imager');
const read = (...p) => fs.readFileSync(path.join(...p), 'utf8');
let bad = 0, n = 0;
const ok = (what, cond, more = '') => { n++; if (!cond) { bad++; console.log(`FAIL ${what} ${more}`); } };

// the window's bundle; `edit` changes the small SDK's text first. Returns esbuild's errors
async function bundle(edit = (s) => s) {
  const swap = { name: 'lordos-desktop', setup(b) {
    b.onResolve({ filter: /^@lordos\/sdk$/ }, () => ({ path: path.join(web, 'sdk.jsx') }));
    b.onResolve({ filter: /platform\.js$/ }, (a) => (path.resolve(a.resolveDir, a.path) === path.join(appDir, 'platform.js') ? { path: path.join(web, 'platform.js') } : undefined));
    b.onLoad({ filter: /desktop\/imager\/web\/sdk\.jsx$/ }, () => ({ contents: edit(read(web, 'sdk.jsx')), loader: 'jsx' }));
  } };
  try {
    const r = await esbuild.build({ entryPoints: [path.join(web, 'main.jsx')], bundle: true, write: false, format: 'esm', target: 'es2022', jsx: 'automatic', logLevel: 'silent',
      loader: { '.json': 'json' }, plugins: [swap], external: ['react', 'react-dom', 'react-dom/client', 'react/jsx-runtime', '@tauri-apps/*'] });
    return r.errors.map((e) => e.text);
  } catch (e) { return e.errors.map((x) => `${x.location?.file}: ${x.text}`); }
}
const errors = await bundle();
ok('apps/imager builds over desktop/imager/web', !errors.length, `\n  ${errors.join('\n  ')}`);
// the check itself: without a name apps/imager imports, it fails
for (const name of ['PasswordField', 'usePassword', 'samePasswords', 'SkinHeader', 'appName', 'getApp', 'View'])
  ok(`without ${name} the build fails`, (await bundle((s) => s.replace(new RegExp(`(export (?:function|const) )${name}\\b`), `$1${name}_`))).some((e) => e.includes(`"${name}"`)));

// what the shared files ask of the platform: the desktop one has it, or they look before using it
const files = ['index.jsx', 'state.js', ...fs.readdirSync(path.join(appDir, 'ui')).map((f) => `ui/${f}`)];
const shared = files.map((f) => read(appDir, f)).join('\n');
const has = new Set([...read(web, 'platform.js').split('export const platform = {')[1].split('\n};')[0].matchAll(/^  (?:async )?([A-Za-z0-9]+)\s*[(:]/gm)].map((m) => m[1]));
const LORDOS_ONLY = new Set(['deriveNow',             // secret fields (a holder's `native`, never true in web/sdk.jsx)
  'useSidebar', 'SidebarToggle', 'SidebarOverlay']);   // a narrow window's sidebar: index.jsx asks for useSidebar first
ok('the platform was read', has.has('drives') && has.has('saveOptions'));
for (const m of new Set([...shared.matchAll(/\bplatform\.([A-Za-z0-9]+)(?!\w*['"])/g)].map((x) => x[1]).filter((x) => x !== 'js')))
  ok(`web/platform.js has ${m}`, has.has(m) || LORDOS_ONLY.has(m));

// and every text they name is in web/catalogs.js, in every language the app offers (Español (España) was offered and gave English)
const { catalogs } = await (async () => {
  const r = await esbuild.build({ entryPoints: [path.join(web, 'catalogs.js')], bundle: true, write: false, format: 'esm', loader: { '.json': 'json' } });
  return import(`data:text/javascript;base64,${Buffer.from(r.outputFiles[0].text).toString('base64')}`);
})();
const keys = new Set([...shared.matchAll(/\b(?:tr?|tOptional)\('([a-zA-Z]+\.[A-Za-z0-9_.]+)'/g)].map((m) => m[1]));
const { LANGUAGES } = await import(path.join(appDir, 'core/catalog.js'));
ok('a catalog for each language offered', LANGUAGES.every((l) => catalogs[l.id]), LANGUAGES.filter((l) => !catalogs[l.id]).map((l) => l.id).join());
ok('texts were found', keys.size > 100, String(keys.size));
keys.add('apps.imager');
for (const k of ['remotedesk.passwordKeep']) keys.delete(k);       // under a secret field only
for (const [lang, c] of Object.entries(catalogs)) {
  const missing = [...keys].filter((k) => { const i = k.indexOf('.'); return c[k.slice(0, i)]?.[k.slice(i + 1)] === undefined; });
  ok(`${lang}: every text is there`, !missing.length, missing.join(', '));
}
console.log(`imager-desktop: ${n} checks, ${bad} failures`);
process.exit(bad ? 1 : 0);
