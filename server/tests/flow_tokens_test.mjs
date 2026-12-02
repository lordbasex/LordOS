// Flow's tokens and Appearance → Transparency (themes/default/tokens.js; issue #313: with it off the menu bar and
// the Dock kept their thin tint without the blur, so "off" looked more transparent than "on"). From server/:
// node tests/flow_tokens_test.mjs
import assert from 'node:assert/strict';
import { createRequire } from 'node:module';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

// the token files import the SDK only for its list of wallpapers: bundled (as a theme is built) with that one name
// stubbed. Needs the repository's node_modules (esbuild).
const root = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..', '..');
let esbuild = null;
for (const p of [path.join(root, 'node_modules'), ...(process.env.NODE_PATH || '').split(':').filter(Boolean)]) {
  try { esbuild = createRequire(path.join(p, 'x.js'))('esbuild'); break; } catch (e) { /* next */ }
}
if (!esbuild) { console.log('needs node_modules (esbuild)'); process.exit(1); }
const sdkStub = { name: 'sdk-stub', setup(b) {
  b.onResolve({ filter: /^@lordos\/sdk$/ }, () => ({ path: 'sdk', namespace: 'stub' }));
  b.onLoad({ filter: /.*/, namespace: 'stub' }, () => ({ contents: 'export const lordosWallpapers = [];', loader: 'js' }));
} };
const load = async (file) => {
  const r = await esbuild.build({ entryPoints: [path.join(root, file)], bundle: true, write: false, format: 'esm', platform: 'neutral', plugins: [sdkStub], logLevel: 'silent' });
  return import(`data:text/javascript;base64,${Buffer.from(r.outputFiles[0].text).toString('base64')}`);
};
const { makeTheme } = await load('themes/default/tokens.js');
const { makeTheme: classic } = await load('themes/classic/tokens.js');

let n = 0;
const ok = (c, m) => { assert.ok(c, m); n++; };
// the alpha of a CSS colour: 1 for #rrggbb, the fourth number of rgba()
const alpha = (c) => { const m = /^rgba\(([^)]+)\)$/.exec(c); return m ? Number(m[1].split(',')[3]) : /^#[0-9a-f]{6}$/i.test(c) ? 1 : NaN; };
const SURFACES = ['menuBg', 'dockBg', 'panelBg'];

for (const mode of ['light', 'dark']) {
  const on = makeTheme({ mode, accent: 'azul', effects: true }), off = makeTheme({ mode, accent: 'azul', effects: false });
  for (const k of SURFACES) {
    ok(alpha(off[k]) === 1, `${mode}: ${k} is solid with Transparency off`);
    ok(alpha(on[k]) < 1, `${mode}: ${k} is translucent with Transparency on`);
    ok(alpha(on[k]) < alpha(off[k]), `${mode}: ${k} is more transparent on than off, never the reverse`);
  }
  ok(on.blur > 0 && off.blur === 0, `${mode}: the blur follows the same switch`);
  ok(alpha(off.dockBorder) > 0 && off.dockBorder !== off.dockBg, `${mode}: the solid Dock keeps a visible edge`);
  // a setting never written (a first start before the default is read) is the opaque, cheapest look everywhere at once
  const none = makeTheme({ mode, accent: 'azul' });
  ok(SURFACES.every((k) => alpha(none[k]) === 1) && none.blur === 0, `${mode}: no value: every surface solid, no blur`);
  // Classic already did this: the two themes agree on what the switch means
  const con = classic({ mode, effects: true }), coff = classic({ mode, effects: false });
  ok(alpha(con.barBg) < 1 && alpha(coff.barBg) === 1 && alpha(con.panelBg) < 1 && alpha(coff.panelBg) === 1, `${mode}: Classic's taskbar and panels agree`);
}
console.log(`flow-tokens-test: ${n} passed, 0 failed`);
