// cube_gating_test.mjs — what reaches the desktop cube (AGENTS.md "The desktop cube", docs/CUBE.md "Security tests").
// Since the maintainer's change of 2026-12-06 community themes may use the cube too: the engine's guards are the
// protection, so this checks that the surface a theme can reach is exactly that and no more. Checks that do not need a
// running lord-server; cube_community_headless.sh runs a community theme against the real policy.
//   1. js_theme.c's community policy reaches at most lord.cube's eight closed calls (no catch-all, no other cube name)
//   2. js_cube.c registers exactly available/open/close/state/snapshot/forget/config; none returns pixels; none sets a
//      guard, the kill switch, the snapshot store or the budget; open is refused to an AI agent's call; the person's
//      press is checked in C (gate.c: cube_gate_open before cube_core_open, the rate limits), never trusted from JS;
//      only main.c notes a press
//   3. the facade (sdk/themeapi.js) never calls lord.cube itself (it reaches it only through the SDK's own code)
//   4. "cube" look-alikes in theme.json "supports" are dropped
//   5. nothing an isolated app or an agent reaches names the cube: the broker (src/sec), app mode (src/app), Hands
//      never names a cube texture; every pixel reader in gpu.c refuses a no-readback texture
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
const scanText = (dir) => {
  let out = '';
  const walk = (d) => { if (!fs.existsSync(d)) return; for (const n of fs.readdirSync(d)) { const p = path.join(d, n); if (fs.statSync(p).isDirectory()) walk(p); else if (/\.[ch]$/.test(n)) out += fs.readFileSync(p, 'utf8'); } };
  walk(dir);
  return out;
};
const skip = (name) => { skipped++; console.log(`skip ${name}`); };

const CALLS = ['available', 'open', 'close', 'state', 'snapshot', 'forget', 'config', 'background'];
const strip = (t) => t.replace(/\/\*[\s\S]*?\*\//g, '').replace(/(^|[^:'"`])\/\/.*$/gm, '$1');

// ---- 1. the community policy ----
const jst = read('server/src/ui/js_theme.c');
const m = jst && /rules\[\]\s*=\s*\{([\s\S]*?)\n\};/.exec(jst);
check('js_theme.c rules[] found', !!m);
if (m) {
  const names = [...m[1].matchAll(/\{\s*"([^"]*)"\s*,/g)].map((x) => x[1]);
  check('rules[] parsed', names.length > 10, `${names.length} rules`);
  check('no catch-all rule', !names.includes('') && !names.includes('.'), JSON.stringify(names.filter((n) => n.length < 2)));
  const cube = names.filter((n) => n === 'cube' || n.startsWith('cube'));
  const okCube = cube.every((n) => n === 'cube.' || CALLS.some((c) => n === `cube.${c}`));
  check('the community policy reaches only lord.cube\'s closed calls', okCube, JSON.stringify(cube));
}

// ---- 2. js_cube.c ----
const jsCube = read('server/src/ui/js_cube.c');
if (!jsCube) skip('server/src/ui/js_cube.c not present (agent E)');
else {
  const code = strip(jsCube);
  const reg = [...code.matchAll(/JS_CFUNC_DEF\(\s*"(\w+)"/g)].map((x) => x[1]).sort();
  check('js_cube.c registers exactly the eight calls', JSON.stringify(reg) === JSON.stringify([...CALLS].sort()), JSON.stringify(reg));
  check('js_cube.c: refuses an AI agent\'s call', /js_run_origin\(\)\s*==\s*HANDS_ORIGIN_AGENT/.test(code) && /hands_injecting\(\)/.test(code));
  check('js_cube.c: takes no path, URL, shader or pixels', !/(\bfopen|(?<![.\w])open\s*\(|\bopenat|glShaderSource|JS_GetArrayBuffer|JS_NewArrayBuffer|\bcurl|https?:)/.test(code));
  check('js_cube.c: nothing reads pixels back', !/gpu_tex_read|glReadPixels|gpu_snap_test_read|cube_snap_tex/.test(code));
  const SETTERS = /cube_guard_(host|closer|reset_kill|session|person_press)|cube_snap_(host|config)|cube_core_(init|turn_off|activation|frame_time|lowend)|cube_gate_(activation|reset|foreign)/g;
  check('js_cube.c: never sets a guard, the kill switch, the store, the budget or a press',
    !SETTERS.test(code), (code.match(SETTERS) || []).join(' '));
  check('js_cube.c: open goes through the gate (the person\'s press, the rate) before the state machine',
    /cube_gate_open\(/.test(code) && code.indexOf('cube_gate_open(') < code.indexOf('cube_core_open('));
  check('js_cube.c: snapshot goes through the gate\'s rate', /cube_gate_snapshot\(/.test(code));
  const main = strip(read('server/src/main.c') || '');
  const acts = [...main.matchAll(/cube_gate_activation\(|cube_core_activation\(/g)].length;
  check('main.c notes the press (on_input)', acts >= 1, `${acts}`);
  const brokered = ['src/sec', 'src/app', 'src/hands', 'src/remote', 'src/ui'].some((d) => /cube_gate_activation\(|cube_core_activation\(|cube_guard_person_press\(/.test(strip(scanText(src(`server/${d}`)))));
  check('no injected path or JS native notes a press (broker, app mode, Hands, remote, ui/js*)', !brokered);
}

// ---- 3. the facade ----
const api = read('sdk/themeapi.js');
check('sdk/themeapi.js found', !!api);
if (api) check('the facade never calls lord.cube itself', !/lord\.cube\b/.test(strip(api)));

// ---- 4. supports look-alikes ----
const meta = await import(src('sdk/thememeta.js'));
if (meta.SUPPORTS.includes('cube')) {
  const odd = meta.cleanThemeMeta({ supports: ['Cube', 'CUBE', 'cube ', ' cube', 'cube\u0000'] }).supports;
  check('look-alike names are dropped', Array.isArray(odd) && odd.length === 0, JSON.stringify(odd));
} else skip('thememeta: "cube" is not a SUPPORTS name');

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
