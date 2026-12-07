// theme_wallpaper_test.mjs — (0.8.9.6.3) each theme's own picture for someone who never chose one: theme.json
// "wallpaper": { "id" } (sdk/thememeta.js), made a built-in id or cat:<id> (sdk/wallpapers.js themeWallpaperRef), and
// the default of findWallpaper and wallpaperIdFor in the running theme (themeDefaultWallpaper); a person's own choice
// always wins. Bundles the real sdk/wallpapers.js with esbuild over a stub '@lordos/runtime' and a stub lord. Also checks
// that every official theme's theme.json names a picture LordOS has. Needs node_modules (esbuild).
import { createRequire } from 'node:module';
import fs from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { cleanThemeMeta } from '../../sdk/thememeta.js';

const here = path.dirname(fileURLToPath(import.meta.url));
const root = path.resolve(here, '..', '..');
const nodePaths = [path.join(root, 'node_modules'), ...(process.env.NODE_PATH || '').split(':').filter(Boolean)];
let esbuild = null;
for (const p of nodePaths) { try { esbuild = createRequire(path.join(p, 'x.js'))('esbuild'); break; } catch (e) { /* next */ } }
if (!esbuild) { console.log('needs node_modules (esbuild)'); process.exit(1); }

let n = 0, bad = 0;
const eq = (what, got, want) => {
  n++;
  const g = JSON.stringify(got), w = JSON.stringify(want);
  if (g !== w) { bad++; console.log(`✗ ${what}\n    got  ${g}\n    want ${w}`); }
};

// theme.json → wallpaperId: "id", or "default" (0.8.9 to 0.8.9.6.2); never a file name or another shape
eq('meta: id', cleanThemeMeta({ wallpaper: { id: 'royal-waves' } }).wallpaperId, 'royal-waves');
eq('meta: the old name', cleanThemeMeta({ wallpaper: { default: 'cyberpunk-panorama', slideshow: true } }).wallpaperId, 'cyberpunk-panorama');
eq('meta: id before default', cleanThemeMeta({ wallpaper: { id: 'royal-waves', default: 'lumo-celestial' } }).wallpaperId, 'royal-waves');
eq('meta: a file name is dropped', cleanThemeMeta({ wallpaper: { id: '../x.jpg' } }).wallpaperId, null);
eq('meta: cat: is not theme.json\'s form', cleanThemeMeta({ wallpaper: { id: 'cat:anime-15-shooting-stars' } }).wallpaperId, null);
eq('meta: none', cleanThemeMeta({}).wallpaperId, null);

const entry = `
import * as W from './sdk/wallpapers.js';
globalThis.__out = W;`;
const stub = {
  name: 'runtime-stub',
  setup(b) {
    b.onResolve({ filter: /^@lordos\/runtime$/ }, () => ({ path: 'runtime', namespace: 'stub' }));
    b.onLoad({ filter: /.*/, namespace: 'stub' }, () => ({ contents: 'export const setLayout = () => {};', loader: 'js' }));
  },
};
const bundle = (await esbuild.build({ stdin: { contents: entry, resolveDir: root, loader: 'js' }, bundle: true, write: false, format: 'iife', plugins: [stub], logLevel: 'silent' })).outputFiles[0].text;
// a session running `theme` (its theme.json `meta`), with catalog files `onDisk` in the shared store
function session(theme, meta, onDisk = []) {
  globalThis.lord = {
    settings: { load: () => '', save: () => true },
    fs: { home: () => '/home/demo', stat: () => null, list: () => onDisk.map(([name, size]) => ({ name, size, dir: false })) },
    themes: { list: () => [{ id: theme, current: true, meta: JSON.stringify(meta) }, { id: 'other', current: false, meta: '{}' }] },
  };
  new Function(bundle)();
  return globalThis.__out;
}

let W = session('classic', { wallpaper: { id: 'royal-waves' } });
eq('a built-in picture by its id', W.themeWallpaperRef('royal-waves'), 'royal-waves');
eq('a catalog picture as cat:<id>', W.themeWallpaperRef('anime-15-shooting-stars'), 'cat:anime-15-shooting-stars');
eq('a picture LordOS doesn\'t have: none', W.themeWallpaperRef('no-such-picture'), null);
eq('Classic: its own default', W.themeDefaultWallpaper(), 'royal-waves');
eq('Classic, never chosen: Royal Waves', W.wallpaperIdFor({ wallpaper: null }, { id: 1, connector: 'DP-1' }), 'royal-waves');
eq('Classic, never chosen: findWallpaper draws it', W.findWallpaper(W.lordosWallpapers, null)?.id, 'royal-waves');
eq('a chosen picture wins', W.wallpaperIdFor({ wallpaper: 'crystal-crown' }, { id: 1, connector: 'DP-1' }), 'crystal-crown');
eq('a display\'s own picture wins', W.wallpaperIdFor({ wallpaper: null, wallpapers: { 'DP-1': 'lumo-celestial' } }, { id: 1, connector: 'DP-1' }), 'lumo-celestial');
eq('a theme that passes its own default keeps it', W.wallpaperIdFor({ wallpaper: null }, { id: 1 }, 'cyberpunk-panorama'), 'cyberpunk-panorama');
eq('a theme\'s entry', W.themeWallpaperFor({ wallpaperId: 'abstract-07-paper-hills' }), 'cat:abstract-07-paper-hills');

W = session('default', {});
eq('a theme without one: LordOS\'s default', W.themeDefaultWallpaper(), W.DEFAULT_WALLPAPER);

// a catalog default (Luna's Paper hills): LordOS's default until the picture is on this computer, then the picture
W = session('luna', { wallpaper: { id: 'abstract-07-paper-hills' } });
eq('Luna: cat:abstract-07-paper-hills', W.themeDefaultWallpaper(), 'cat:abstract-07-paper-hills');
eq('Luna, not downloaded: LordOS\'s default shows', W.findWallpaper(W.lordosWallpapers, null)?.id, W.DEFAULT_WALLPAPER);
const bundled = [...W.lordosWallpapers, { id: 'abstract-07-paper-hills', name: 'Paper hills', src: 'assets/paper-hills.jpg' }];
eq('Luna, not downloaded, with its bundled copy: the copy shows', W.findWallpaper(bundled, null)?.src, 'assets/paper-hills.jpg');
eq('the same through wallpaperIdFor (as a theme draws it)', W.findWallpaper(bundled, W.wallpaperIdFor({ wallpaper: null }, { id: 1 }))?.src, 'assets/paper-hills.jpg');
eq('a chosen picture never falls to the bundled copy', W.findWallpaper(bundled, 'crystal-crown')?.id, 'crystal-crown');
const hills = W.stillItems.find((it) => it.id === 'abstract-07-paper-hills');
W = session('luna', { wallpaper: { id: 'abstract-07-paper-hills' } }, hills.variants.map((v) => [`${v.sha256}.jpg`, v.size]));
eq('Luna, downloaded: the picture shows', W.findWallpaper(W.lordosWallpapers, null)?.id, 'cat:abstract-07-paper-hills');
eq('Luna, downloaded: the catalog file before the bundled copy', W.findWallpaper(bundled, null)?.id, 'cat:abstract-07-paper-hills');
eq('Luna, downloaded, a chosen built-in still wins', W.findWallpaper(W.lordosWallpapers, 'crystal-crown')?.id, 'crystal-crown');

// every official theme names a picture LordOS has (the pinned LordOS-themes-official commit)
const want = { default: 'lumo-celestial', classic: 'royal-waves', workspaces: 'cyberpunk-panorama', luna: 'abstract-07-paper-hills' };
for (const [id, pic] of Object.entries(want)) {
  const m = cleanThemeMeta(JSON.parse(fs.readFileSync(path.join(root, 'themes', id, 'theme.json'), 'utf8')), id);
  eq(`themes/${id}: its own picture`, m.wallpaperId, pic);
  eq(`themes/${id}: LordOS has it`, W.themeWallpaperRef(m.wallpaperId) !== null, true);
}

// (2026-12-06) "background": "aquarium": no wallpaper, the cube's live tank (sdk/thememeta.js themeBackground); only with
// "cube" in supports, and only that value
eq('background: aquarium with cube', cleanThemeMeta({ background: 'aquarium', supports: ['cube'] }).background, 'aquarium');
eq('background: community theme too', cleanThemeMeta({ background: 'aquarium', supports: ['cube'], community: true }).background, 'aquarium');
eq('background: without cube, nothing', cleanThemeMeta({ background: 'aquarium', supports: ['accent'] }).background, '');
eq('background: without supports, nothing', cleanThemeMeta({ background: 'aquarium' }).background, '');
eq('background: another value, nothing', [cleanThemeMeta({ background: 'video', supports: ['cube'] }).background,
  cleanThemeMeta({ background: { kind: 'aquarium' }, supports: ['cube'] }).background, cleanThemeMeta({}).background], ['', '', '']);

console.log(bad ? `theme-wallpaper-test: ${bad} of ${n} failed` : `theme-wallpaper-test: ${n}/${n} ok`);
process.exit(bad ? 1 : 0);
