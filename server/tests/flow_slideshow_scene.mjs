// flow_slideshow_scene.mjs — (0.8.10.3, GitHub #478) the wallpaper slideshow in Flow, run by tests/workspaces_test.mjs:
// node tests/workspaces_test.mjs flow_slideshow_scene.mjs default. Flow's theme.json declares "slideshow": true and its
// desktop draws the SDK's SlideshowWallpapers (sdk/slideshow.jsx) in place of its still pictures while it is on, as
// Workspaces does (workspaces_scene.mjs). Two displays side by side. Prints "ok <name>" or "FAIL <name> <detail>".
import meta from '../../themes/default/theme.json';

const React = (await import('react')).default;
const rt = await import('@lordos/runtime');
const sdk = await import('@lordos/sdk');
await import('../../themes/default/index.jsx');
const { parents, removed, props } = globalThis.__lordTest;
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 5)); };
const check = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  console.log(g === w ? `ok ${name}` : `FAIL ${name} got ${g}, want ${w}`);
};
const attached = (id) => { for (let n = id; n; n = parents.get(n)) if (removed.has(n)) return false; return parents.has(id); };

const A = { id: 1, name: 'LordOS', connector: 'DP-1', x: 0, y: 0, w: 1920, h: 1080, scale: 100, main: true };
const B = { id: 2, name: 'LordOS', connector: 'DP-2', x: 1920, y: 0, w: 1920, h: 1080, scale: 100, main: false };
lord.screen.displays = [A, B]; lord.screen.width = 3840; lord.screen.height = 1080; globalThis.__lordScreen();
sdk.settings.set({ welcomeShown: true });
rt.render(React.createElement(() => globalThis.__shellElement));
await flush();

// the theme says so: Settings → Wallpaper shows the slideshow's section for it (sdk/thememeta.js wallpaperSlideshow)
check('flow: theme.json declares the slideshow', sdk.cleanThemeMeta(meta, 'default').wallpaperSlideshow, true);

const slides = () => [...props].filter(([id, p]) => typeof p.src === 'string' && p.src.startsWith('thumb:') && p.src.includes('/cyberpunk/') && attached(id)).map(([, p]) => p.src);
check('flow: off by default', slides().length, 0);
sdk.settings.set(sdk.slideshowPatch(sdk.settings.get(), { on: true, category: 'cyberpunk', perDisplay: true }));
await flush();
check('flow: on, a picture per display, two different ones', [slides().length, new Set(slides()).size], [2, 2]);
sdk.settings.set(sdk.slideshowPatch(sdk.settings.get(), { perDisplay: false }));
await flush();
check('flow: one picture for every display', [slides().length, new Set(slides()).size], [2, 1]);
// choosing a picture (Settings, the Control Center's quick pictures) ends it, and the still pictures come back
sdk.settings.set({ wallpaper: 'lumo-celestial', ...sdk.slideshowStop(sdk.settings.get()) });
await flush();
check('flow: a picture chosen ends it', [sdk.settings.get().slideshow.on, slides().length], [false, 0]);
process.exit(0);
