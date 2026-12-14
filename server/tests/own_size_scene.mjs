// own_size_scene.mjs — a Linux or Android window whose app takes a size of its own stays inside the work area, in every
// theme (QA 2026-12-13, N-2), run by tests/workspaces_test.mjs:
// node tests/workspaces_test.mjs own_size_scene.mjs <default|classic|workspaces>.
// In the theme's real tree and through the SDK's own Wayland handler (sdk/wayland.js): an Android app's window shows at
// a small size, then its app commits a surface the size of Android's whole display, which is the work area (VLC does;
// Android does not shrink it by itself). Before, the frame grew to that size plus the theme's title bar and borders, so
// its bottom lay under the Dock or the taskbar. Prints "ok <name>" or "FAIL <name> <detail>".
const React = (await import('react')).default;
const rt = await import('@lordos/runtime');
const sdk = await import('@lordos/sdk');
const theme = globalThis.__themeUnderTest;
if (theme === 'default') await import('../../themes/default/index.jsx');
else if (theme === 'classic') await import('../../themes/classic/index.jsx');
else await import('../../themes/workspaces/index.jsx');
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 5)); for (let i = 0; i < 10; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, got, want) => {
  const g = JSON.stringify(got), w = JSON.stringify(want);
  console.log(g === w ? `ok ${name}` : `FAIL ${name} got ${g}, want ${w}`);
};

const D = { id: 1, name: 'LordOS', x: 0, y: 0, w: 1920, h: 1080, scale: 100, main: true };
lord.screen.displays = [D]; lord.screen.width = 1920; lord.screen.height = 1080; globalThis.__lordScreen();
sdk.settings.set({ welcomeShown: true });
rt.render(React.createElement(() => globalThis.__shellElement));
await flush();

const area = sdk.workArea(D);
const inside = (f) => !!f && f.x >= area.x && f.y >= area.y && f.x + f.w <= area.x + area.w && f.y + f.h <= area.y + area.h;
const frameOf = (sid) => { const w = sdk.windows.get().find((x) => x.args?.surface === sid); return w ? sdk.wm.frame(w) : null; };
check('the theme reserves room for its bars (or is the whole display)', area.w > 0 && area.h > 0 && area.w <= D.w && area.h <= D.h, true);

// an Android app (app id waydroid.<package>) and a plain Linux app: both through the same handler
const apps = [[41, 'waydroid.org.videolan.vlc', 'VLC'], [42, 'org.example.Plain', 'Plain']];
for (const [sid, appId, title] of apps) {
  globalThis.__lordWayland(sid, 'map', { width: 640, height: 420, appId, title });
  await flush();
  const f0 = frameOf(sid);
  check(`${title}: it shows, inside the work area`, inside(f0), true);
  // the app's surface is now the work area's size (Android's display)
  globalThis.__lordWayland(sid, 'geometry', { width: area.w, height: area.h });
  await flush();
  const f1 = frameOf(sid);
  check(`${title}: a surface the size of the work area: the frame is the work area, none of it under a bar`, f1 && { x: f1.x, y: f1.y, w: f1.w, h: f1.h }, { x: area.x, y: area.y, w: area.w, h: area.h });
  // and larger than the display
  globalThis.__lordWayland(sid, 'geometry', { width: D.w + 400, height: D.h + 300 });
  await flush();
  check(`${title}: a surface larger than the display: still inside`, inside(frameOf(sid)), true);
  // a size that fits is the app's own, the theme's frame around it
  globalThis.__lordWayland(sid, 'geometry', { width: 800, height: 500 });
  await flush();
  const f2 = frameOf(sid);
  check(`${title}: a size that fits: the app's, with the theme's frame`, !!f2 && f2.w >= 800 && f2.w < 840 && f2.h >= 500 && f2.h < 600 && inside(f2), true);
}
process.exit(0);
