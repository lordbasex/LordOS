// hidkeys_test.mjs — (0.8.8.6) special keys and buttons per device: the shortcut dispatcher with an MX Keys and an
// MX Master 3 (sdk/shortcuts.js, sdk/hiddevices.js, assets/devices/profiles.json). Bundles tests/hidkeys_scene.mjs
// with esbuild (as the theme is built) over a stub `lord` whose lord.input names the device of each key and lists
// the two devices as lord-server reported them on the maintainer's machine; it records what reaches lord.sound,
// lord.session, lord.input.tap and lord.wayland.claimKeys. Needs node and the repository's node_modules (esbuild).
import { createRequire } from 'node:module';
import { spawnSync } from 'node:child_process';
import { mkdtempSync, writeFileSync, rmSync, readdirSync, readFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, '..', '..');
const nodePaths = [path.join(root, 'node_modules'), ...(process.env.NODE_PATH || '').split(':').filter(Boolean)];
let esbuild = null;
for (const p of nodePaths) { try { esbuild = createRequire(path.join(p, 'x.js'))('esbuild'); break; } catch (e) { /* next */ } }
if (!esbuild) { console.log('needs node_modules (esbuild)'); process.exit(1); }

// the native namespaces the SDK and the runtime use: absent in the stub unless given, as in a session without them
const NS = new Set();
for (const d of ['sdk', 'runtime']) {
  for (const f of readdirSync(path.join(root, d))) {
    if (!/\.(m?js|jsx)$/.test(f)) continue;
    for (const m of readFileSync(path.join(root, d, f), 'utf8').matchAll(/lord\.([A-Za-z_]+)\.[A-Za-z_]+\(/g)) NS.add(m[1]);
  }
}

const MOCK = `globalThis.__lordTest = (() => {
  const T = { source: '', calls: [], taps: [], claims: [] };
  let nextId = 1;
  const ns = (o) => new Proxy(o, { get: (x, k) => (k in x ? x[k] : () => undefined) });
  const base = {
    screen: { width: 1920, height: 1080, displays: [], mirror: false },
    version: 'test', now: () => Date.now(), stats: () => ({}),
    getLayout: () => [0, 0, 100, 100],
    createNode: () => nextId++,
    setStyle: () => {}, setText: () => {}, appendChild: () => {}, insertBefore: () => {}, removeChild: () => {}, destroy: () => {},
    locale: { languages: () => ['en'], get: () => 'en', catalog: () => null },
    settings: { load: () => '{}', save: () => true },
    session: ns({ managed: () => true, lock: () => { T.calls.push('lock'); } }),
    sound: ns({
      state: () => ({ connected: true, sinks: [{ index: 31, name: 'out', description: 'Out', default: true, level: 0.4, mute: false }],
        sources: [{ index: 7, name: 'mic', description: 'Mic', default: true, level: 0.5, mute: false, monitorOf: -1 }], inputs: [], outputs: [] }),
      setMute: (kind, index, on) => { T.calls.push('setMute:' + kind + ':' + index + ':' + on); return true; },
      setVolume: (kind, index, v) => { T.calls.push('setVolume:' + kind + ':' + index + ':' + v); return true; },
    }),
    input: ns({
      keySource: () => T.source,
      tap: (code) => { T.taps.push(code); return true; },
      hidDevices: () => [
        { name: 'Logitech MX Keys', bus: 3, vendor: 0x046d, product: 0x408a, keyboard: true, mouse: true, touch: false,
          keys: '3f00033fff 0 0 483ffff17aff32d bfd4444600000000 ffff0001 130ff38b17d007 ffff7bfad941dfff ffbeffdfffefffff fffffffffffffffe', rel: '1943' },
        { name: 'Logitech MX Master 3', bus: 3, vendor: 0x046d, product: 0x4082, keyboard: true, mouse: true, touch: false,
          keys: 'ffff0000 1000000000007 ff9f207ac14057ff febeffdfffefffff fffffffffffffffe', rel: '1943' },
      ],
    }),
    wayland: ns({ claimKeys: (list) => { T.claims.push(list); return list.length; }, grabKeys: () => true }),
  };
  for (const ns of ${JSON.stringify([...NS])}) if (!(ns in base)) base[ns] = undefined;
  const noop = () => undefined;
  globalThis.lord = new Proxy(base, { get: (o, k) => (k in o ? o[k] : typeof k === 'string' ? noop : undefined) });
  globalThis.setInterval = () => 0;
  return T;
})();`;

const dir = mkdtempSync(path.join(tmpdir(), 'lord-hidkeys-'));
let bad = 0, n = 0;
try {
  const out = await esbuild.build({
    entryPoints: [path.join(here, 'hidkeys_scene.mjs')], bundle: true, write: false, format: 'esm',
    platform: 'node', target: 'es2022', nodePaths, logLevel: 'error', jsx: 'automatic',
    alias: { '@lordos/runtime': path.join(root, 'runtime', 'index.js'), '@lordos/sdk': path.join(root, 'sdk', 'index.js') },
    define: { 'process.env.NODE_ENV': '"production"' },
    banner: { js: MOCK },
  });
  const file = path.join(dir, 'hidkeys_scene.mjs');
  writeFileSync(file, out.outputFiles[0].contents);
  const r = spawnSync(process.execPath, [file], { encoding: 'utf8' });
  for (const line of r.stdout.split('\n').filter(Boolean)) {
    n++;
    if (!line.startsWith('ok ')) { bad++; console.log(`✗ ${line}`); }
  }
  if (r.status !== 0 || !n) { bad++; console.log(`✗ the scene failed (${r.status}): ${r.stderr.slice(0, 3000)}`); }
  console.log(`hidkeys: ${n} checks, ${bad} failures`);
} finally {
  rmSync(dir, { recursive: true, force: true });
}
process.exit(bad ? 1 : 0);
