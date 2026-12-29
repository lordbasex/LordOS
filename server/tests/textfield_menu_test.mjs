// textfield_menu_test.mjs — (0.8.8.8) the SDK's text fields with the mouse and the history: a right or middle click
// moves no caret, the right-click menu (Undo, Redo, Cut, Copy, Paste, Delete, Select All) edits as the keys do,
// Ctrl+Z and Ctrl+Shift+Z undo and redo, a triple click selects the line, and a selection is the primary selection a
// middle click pastes. Bundles tests/textfield_menu_scene.mjs
// with esbuild (as the theme is built) over a stub `lord` that keeps the node tree, its texts and a clipboard, runs
// it, and reads its checks. Needs node and the repository's node_modules (esbuild, react, react-reconciler).
// An argument names another scene over the same stub: tests/password_field_scene.mjs (the eye and the Caps Lock hint),
// tests/screencast_scene.mjs (the ScreenCast chooser), tests/webapps_get_scene.mjs (Get of a web app, the engine first), tests/webapps_restart_settings_scene.mjs (Settings → Web apps: Restart, Force Quit, the engine),
// tests/webapps_sheet_scene.mjs (the Store's "Add from an address"
// sheet), tests/store_trademark_scene.mjs (the trademark notice of the Store's web apps),tests/theme_portal_scene.mjs (only the theme's ThemeProvider sets the portal's colors),
// tests/clipboard_snippets_scene.mjs (the clipboard's Snippets tab, GitHub #205),
// tests/notes_editor_scene.mjs (Notes' Edit menu and right-click menu, GitHub #117), tests/notes_clip_scene.mjs (the clipboard panel's full view over Notes: a click on a row selects it, NC-1), tests/notes_breaks_scene.mjs (Notes'
// reading view keeps the typed line breaks, GitHub #169), tests/screenshots_newcapture_scene.mjs (New Screenshot in the
// markup editor, GitHub #166), tests/screenshots_displays_scene.mjs (Screenshots with several displays, GitHub #252), tests/screenshots_toolbar_scene.mjs (the Screenshots toolbar and its Options menu),
// tests/mail_window_scene.mjs and tests/mail_list10k_scene.mjs (Mail's window, its Settings, a 10,000-message list), tests/mail_compose_scene.mjs (Mail's compose window, stage 2),
// tests/menu_flip_scene.mjs (a menu button at the bottom of an isolated window opens upward), tests/store_origin_scene.mjs (an origin's second column in the Store: Installed first, then its categories). A scene with a tests/<scene>_sdk.js next to it gets that file as '@lordos/sdk': the few SDK modules it needs,
// not the whole desktop.
import { createRequire } from 'node:module';
import { spawnSync } from 'node:child_process';
import { mkdtempSync, writeFileSync, rmSync, readFileSync, existsSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, '..', '..');
const nodePaths = [path.join(root, 'node_modules'), ...(process.env.NODE_PATH || '').split(':').filter(Boolean)];
let esbuild = null;
for (const p of nodePaths) { try { esbuild = createRequire(path.join(p, 'x.js'))('esbuild'); break; } catch (e) { /* next */ } }
if (!esbuild) { console.log('needs node_modules (esbuild)'); process.exit(1); }

// A stub lord: nodes, their parents and texts (and which were taken out of the tree), a clipboard and a primary selection, the English shell catalog, every character 10 px wide; any
// other native call is a no-op.
const textsEn = Object.fromEntries(['shell', 'privacy'].map((ns) => [ns, readFileSync(path.join(root, 'assets', 'locales', 'en', `${ns}.json`), 'utf8')]));
const MOCK = `globalThis.__lordTest = (() => {
  const styles = new Map(), parents = new Map(), texts = new Map(), removed = new Set(), clip = { text: '' }, prim = { text: '' };
  let nextId = 1;
  const noop = () => undefined;
  const base = {
    screen: { width: 1920, height: 1080, displays: [], mirror: false },
    version: 'test', now: () => Date.now(), stats: () => ({}),
    getLayout: () => [0, 0, 1920, 1080],
    measureText: (s) => [...String(s)].length * 10,
    createNode: () => { const id = nextId++; styles.set(id, {}); return id; },
    setStyle: (id, k, v) => { const s = styles.get(id); if (!s) return; if (v === undefined) delete s[k]; else s[k] = v; },
    setText: (id, s) => { texts.set(id, s); },
    appendChild: (p, c) => { parents.set(c, p); removed.delete(c); },
    insertBefore: (p, c) => { parents.set(c, p); removed.delete(c); },
    removeChild: (p, c) => { if (parents.get(c) === p) { parents.delete(c); removed.add(c); } },
    destroy: (id) => { removed.add(id); },
    clipboard: { get: () => clip.text, set: (s) => { clip.text = s; } },
    primary: { get: () => prim.text, set: (s) => { prim.text = s; return true; } },
    ime: new Proxy({}, { get: () => noop }),
    text: { direction: () => 'ltr' },
    locale: { languages: () => ['en'], get: () => 'en', catalog: (lang, ns) => (lang === 'en' && (${JSON.stringify(textsEn)})[ns] || null) },
    settings: { load: () => '{}' },
  };
  globalThis.lord = new Proxy(base, { get: (o, k) => (k in o ? o[k] : typeof k === 'string' ? noop : undefined) });
  return { styles, parents, texts, removed, clip, prim };
})();`;

const scene = process.argv[2] || 'textfield_menu_scene.mjs';
const sdkShim = path.join(here, `${path.basename(scene, '.mjs')}_sdk.js`);
const dir = mkdtempSync(path.join(tmpdir(), 'lord-textfield-menu-'));
let bad = 0, n = 0;
try {
  const out = await esbuild.build({
    entryPoints: [path.join(here, path.basename(scene))], bundle: true, write: false, format: 'esm',
    platform: 'node', target: 'es2022', nodePaths, logLevel: 'error', jsx: 'automatic',
    alias: { '@lordos/runtime': path.join(root, 'runtime', 'index.js'), ...(existsSync(sdkShim) ? { '@lordos/sdk': sdkShim } : {}) }, define: { 'process.env.NODE_ENV': '"production"' },
    banner: { js: MOCK },
  });
  const file = path.join(dir, 'scene.mjs');
  writeFileSync(file, out.outputFiles[0].contents);
  const r = spawnSync(process.execPath, [file], { encoding: 'utf8' });
  for (const line of r.stdout.split('\n').filter(Boolean)) {
    n++;
    if (!line.startsWith('ok ')) { bad++; console.log(`✗ ${line}`); }
  }
  if (r.status !== 0 || !n) { bad++; console.log(`✗ the scene failed (${r.status}): ${r.stderr.slice(0, 2000)}`); }
  console.log(`${path.basename(scene, '.mjs')}: ${n} checks, ${bad} failures`);
} finally {
  rmSync(dir, { recursive: true, force: true });
}
process.exit(bad ? 1 : 0);
