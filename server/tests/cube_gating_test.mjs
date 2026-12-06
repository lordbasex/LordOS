// cube_gating_test.mjs — the desktop cube is for LordOS's official themes only (AGENTS.md "The desktop cube",
// docs/CUBE.md "Security tests"). Checks that do not need a running lord-server; cube_community_headless.sh runs a
// community theme against the real policy.
//   1. js_theme.c's community policy (rules[]) has no rule that reaches lord.cube.* (no "cube" name, no prefix that
//      covers it, no catch-all)
//   2. sdk/themeapi.js's facade lists none of the cube's names
//   3. sdk/thememeta.js: "cube" is dropped from a community theme's supports (its theme.json says community, or it was
//      installed from a file) and kept for an official one
//   4. js_cube.c (when present) refuses a community theme, an isolated app and an AI agent's call, takes no pixels,
//      shaders, paths or URLs, and is registered only in the main realm
//   5. nothing an isolated app or an agent reaches names the cube: the broker (src/sec/broker*.c), Hands
//      (src/hands*) and the capture paths never call a cube texture
// Run from server/: node tests/cube_gating_test.mjs
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.join(here, '..', '..');
const src = (p) => path.join(root, p);
const read = (p) => (fs.existsSync(src(p)) ? fs.readFileSync(src(p), 'utf8') : null);
let ok = 0, bad = 0, skipped = 0;
function check(name, cond, detail = '') {
  if (cond) ok++;
  else { bad++; console.log(`FAIL ${name}${detail ? `\n  ${detail}` : ''}`); }
}
const skip = (name) => { skipped++; console.log(`skip ${name}`); };

// ---- 1. the community policy ----
const jst = read('server/src/ui/js_theme.c');
const m = jst && /rules\[\]\s*=\s*\{([\s\S]*?)\n\};/.exec(jst);
check('js_theme.c rules[] found', !!m);
if (m) {
  const names = [...m[1].matchAll(/\{\s*"([^"]*)"\s*,/g)].map((x) => x[1]);
  check('rules[] parsed', names.length > 10, `${names.length} rules`);
  const reaches = names.filter((n) => n === '' || n === 'cube' || n.startsWith('cube') || ('cube.open'.startsWith(n) && n.endsWith('.')));
  check('no community rule reaches lord.cube.*', reaches.length === 0, `rules: ${JSON.stringify(reaches)}`);
}

// ---- 2. the facade ----
const api = read('sdk/themeapi.js');
check('sdk/themeapi.js found', !!api);
if (api) {
  const lists = [...api.matchAll(/const (COMPONENTS|FUNCTIONS)\s*=\s*\[([\s\S]*?)\];/g)];
  check('facade lists found', lists.length === 2, `${lists.length}`);
  const names = lists.flatMap((l) => [...l[2].matchAll(/'([^']+)'/g)].map((x) => x[1]));
  const cubeish = names.filter((n) => /cube/i.test(n));
  check('the facade lists no cube name', cubeish.length === 0, JSON.stringify(cubeish));
  const code = api.replace(/\/\*[\s\S]*?\*\//g, '').replace(/(^|[^:'"`])\/\/.*$/gm, '$1');
  check('the facade never calls lord.cube itself', !/lord\.cube\b/.test(code));
}

// ---- 3. supports ----
const meta = await import(src('sdk/thememeta.js'));
if (!meta.SUPPORTS.includes('cube')) skip('thememeta: "cube" is not a SUPPORTS name yet (agent T)');
else {
  const off = meta.cleanThemeMeta({ supports: ['accent', 'cube'] }).supports;
  check('an official theme keeps "cube"', Array.isArray(off) && off.includes('cube'), JSON.stringify(off));
  const com = meta.cleanThemeMeta({ community: true, supports: ['accent', 'cube', 'cube'] }).supports;
  check('a community theme loses "cube"', Array.isArray(com) && !com.includes('cube') && com.includes('accent'), JSON.stringify(com));
  check('themeSupports: community entry never supports cube', !meta.themeSupports({ community: true, supports: ['cube'] }, 'cube'));
  check('themeSupports: installed from a file (user) never supports cube', !meta.themeSupports({ user: true, supports: ['cube'] }, 'cube'));
  check('themeSupports: official entry that lists it supports cube', meta.themeSupports({ supports: ['cube'] }, 'cube'));
  check('themeSupports: official entry that does not list it', !meta.themeSupports({ supports: ['accent'] }, 'cube'));
  // case and look-alikes never pass
  const odd = meta.cleanThemeMeta({ supports: ['Cube', 'CUBE', 'cube ', ' cube', 'cube\u0000'] }).supports;
  check('look-alike names are dropped', Array.isArray(odd) && odd.length === 0, JSON.stringify(odd));
}

// ---- 4. js_cube.c ----
const jsCube = read('server/src/ui/js_cube.c');
if (!jsCube) skip('server/src/ui/js_cube.c not present yet (agent E)');
else {
  check('js_cube.c: refuses a community theme', /js_community_theme\s*\(/.test(jsCube));
  check('js_cube.c: refuses an isolated app or the broker', /app_mode|is_app|isolated|broker/i.test(jsCube));
  check('js_cube.c: refuses an AI agent (Hands)', /hands_injecting|hands_.*inject|agent/.test(jsCube));
  const jsCode = jsCube.replace(/\/\*[\s\S]*?\*\//g, '').replace(/\/\/.*$/gm, '');
  check('js_cube.c: takes no path, URL, shader or pixels', !/(\bfopen|(?<![.\w])open\s*\(|\bopenat|glShaderSource|JS_GetArrayBuffer|\bcurl|https?:)/.test(jsCode),
    'a file, shader source or buffer call in js_cube.c');
  check('js_cube.c: no call returns a snapshot (no readback)', !/gpu_tex_read|glReadPixels/.test(jsCube));
}

// ---- 5. what isolated apps, agents and captures reach ----
const scan = (dir, re) => {
  const hits = [];
  const walk = (d) => {
    if (!fs.existsSync(d)) return;
    for (const n of fs.readdirSync(d)) {
      const p = path.join(d, n);
      const st = fs.statSync(p);
      if (st.isDirectory()) walk(p);
      else if (/\.[ch]$/.test(n) && re.test(fs.readFileSync(p, 'utf8'))) hits.push(path.relative(root, p));
    }
  };
  walk(dir);
  return hits;
};
const brokerHits = scan(src('server/src/sec'), /\bcube_|lord\.cube|"cube\./);
check('the broker (src/sec) never names the cube', brokerHits.length === 0, brokerHits.join(' '));
const appHits = scan(src('server/src/app'), /\bcube_|lord\.cube/);
check('isolated app mode (src/app) never names the cube', appHits.length === 0, appHits.join(' '));
// Hands may only close the cube (cube_core_foreign_input / a close) and say open/closed: never read a texture
const handsFiles = fs.readdirSync(src('server/src')).filter((n) => /^hands.*\.[ch]$/.test(n)).map((n) => `server/src/${n}`)
  .concat(fs.existsSync(src('server/src/hands')) ? fs.readdirSync(src('server/src/hands')).filter((n) => /\.[ch]$/.test(n)).map((n) => `server/src/hands/${n}`) : []);
const handsBad = handsFiles.filter((f) => /cube_snap|cube_tex|cube_face_tex|snapshot_tex/.test(read(f) || ''));
check('Hands never names a cube texture', handsBad.length === 0, handsBad.join(' '));
// any reader of GPU textures must refuse a no_readback one (when the flag exists)
const gpuC = read('server/src/gpu/gpu.c') || '';
if (!/noread|no_readback/.test(gpuC)) skip('gpu.c: no-readback not present yet (agents E/S)');
else {
  // the GL build's readers (the CPU build's one-line stubs return -1 anyway): every function that hands pixels back
  const bodies = [];
  for (const m of gpuC.matchAll(/\n(?:int|GpuTex \*|void)\s+(gpu_tex_read\w*|gpu_frost_image|gpu_draw_frosted)\s*\(/g)) {
    let i = gpuC.indexOf('{', m.index), depth = 0, j = i;
    for (; j < gpuC.length; j++) { if (gpuC[j] === '{') depth++; else if (gpuC[j] === '}' && --depth === 0) break; }
    const body = gpuC.slice(i, j + 1);
    const stub = body.replace(/\(void\)\s*\w+;/g, '').replace(/[{}\s]/g, '') === 'return-1;';      /* the CPU build's */
    if (!stub) bodies.push([m[1], body]);
  }
  check('gpu.c: texture readers found', bodies.length >= 4, `${bodies.length}`);
  // a reader may refuse through its shared core (frost_core): look one call deep
  const helper = (body) => [...body.matchAll(/\b(frost_\w+|tex_read\w*)\s*\(/g)].map((m) => m[1]).some((h) => {
    const i = gpuC.search(new RegExp(`\\nstatic [^\\n]*\\b${h}\\s*\\(`));
    return i >= 0 && /noread|no_readback/.test(gpuC.slice(i, gpuC.indexOf('\n}', i)));
  });
  for (const [name, body] of bodies) check(`gpu.c: ${name} refuses a no-readback texture`, /noread|no_readback/.test(body) || helper(body));
}

console.log(`cube-gating: ${ok} ok, ${bad} failed, ${skipped} skipped`);
process.exit(bad ? 1 : 0);
