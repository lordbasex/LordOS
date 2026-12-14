// cascade_scene.mjs — a new window is never put exactly on one that shows, in every theme (QA 2026-12-13, O-2), run by
// tests/workspaces_test.mjs: node tests/workspaces_test.mjs cascade_scene.mjs <default|classic|workspaces>.
// In the theme's real tree, through the SDK's own Wayland handler (sdk/wayland.js) and wm.open (sdk/windows.js). The
// cascade went by the count of open windows alone: a window opens, a second one opens, the first closes, a third opens
// while the count is what it was for the second, and it landed exactly on it (an Android app's loading window comes
// and goes like that). Prints "ok <name>" or "FAIL <name> <detail>".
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
const apart = (a, b) => !!a && !!b && (Math.abs(a.x - b.x) >= 8 || Math.abs(a.y - b.y) >= 8);
const bySurface = (sid) => { const w = sdk.windows.get().find((x) => x.args?.surface === sid); return w ? sdk.wm.frame(w) : null; };

// ---- Android (and Linux) windows: sdk/wayland.js ----
globalThis.__lordWayland(51, 'map', { width: 400, height: 300, appId: 'org.example.Passing', title: 'Passing' });
await flush();
globalThis.__lordWayland(52, 'map', { width: 921, height: 576, appId: 'waydroid.org.example.one', title: 'One' });
await flush();
globalThis.__lordWayland(51, 'unmap', {});
await flush();
globalThis.__lordWayland(53, 'map', { width: 921, height: 576, appId: 'waydroid.org.example.two', title: 'Two' });
await flush();
const a1 = bySurface(52), a2 = bySurface(53);
check('Android: both windows show, inside the work area', inside(a1) && inside(a2), true);
check(`Android: the second is not exactly on the first (${JSON.stringify(a1 && [a1.x, a1.y])} then ${JSON.stringify(a2 && [a2.x, a2.y])})`, apart(a1, a2), true);
check('Android: one step of the cascade away', !!a1 && !!a2 && Math.abs(a2.x - a1.x) <= 4 * 24 && Math.abs(a2.y - a1.y) <= 4 * 24, true);
globalThis.__lordWayland(54, 'map', { width: 921, height: 576, appId: 'waydroid.org.example.three', title: 'Three' });
await flush();
const a3 = bySurface(54);
check('Android: a third is on neither', apart(a3, a1) && apart(a3, a2) && inside(a3), true);
for (const sid of [52, 53, 54]) globalThis.__lordWayland(sid, 'unmap', {});
await flush();

// ---- LordOS's own apps: sdk/windows.js place ----
const ids = sdk.listApps().map((a) => a.id);
const two = ids.filter((id) => { const a = sdk.getApp(id); return a && !a.fixed && !a.isolated && !a.package && !a.single; });
const frameOfId = (id) => { const w = sdk.windows.get().find((x) => x.id === id); return w ? sdk.wm.frame(w) : null; };
const before = sdk.windows.get().length;
const p = sdk.wm.open(two[0], { instance: 'passing' });
await flush();
const n1 = sdk.wm.open(two[1], { instance: 'one' });
await flush();
sdk.wm.close(p, true);
await flush();
const n2 = sdk.wm.open(two[1], { instance: 'two' });
await flush();
const f1 = frameOfId(n1), f2 = frameOfId(n2);
check(`LordOS apps (${two[1]}): two windows opened with the same count of windows show`, !!f1 && !!f2 && sdk.windows.get().length === before + 2, true);
check(`LordOS apps: the second is not exactly on the first (${JSON.stringify(f1 && [f1.x, f1.y])} then ${JSON.stringify(f2 && [f2.x, f2.y])})`, apart(f1, f2), true);
check('LordOS apps: both inside the work area', inside(f1) && inside(f2), true);
process.exit(0);
