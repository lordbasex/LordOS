// surface_carry_scene.mjs — what the windows lord-server keeps connected (Linux, Android and isolated LordOS apps: Mail's
// compose windows) keep across a change of language and a live theme switch (QA 0.8.10.2 RC1-04 and RC1-06), run by
// tests/workspaces_test.mjs: node tests/workspaces_test.mjs surface_carry_scene.mjs <default|classic|workspaces>.
// In the theme's real tree and through the SDK's own Wayland handler (sdk/wayland.js):
//   RC1-04: a change of language put the app's name over every isolated app window's title, so a compose window titled
//           with its subject became "Mail". A window titled with its own text keeps it; one titled with its app id still
//           gets the app's name in the new language.
//   RC1-06: a minimized Mail window came back shown after a theme switch. themes.use now saves which of those windows
//           were minimized (settings.themeMinimized) and the new context minimizes each again as lord-server announces it.
// Prints "ok <name>" or "FAIL <name> <detail>".
const React = (await import('react')).default;
const rt = await import('@lordos/runtime');
const sdk = await import('@lordos/sdk');
const { startThemeStack } = await import('../../sdk/themestack.js');
const theme = globalThis.__themeUnderTest;
if (theme === 'default') await import('../../themes/default/index.jsx');
else if (theme === 'classic') await import('../../themes/classic/index.jsx');
else await import('../../themes/workspaces/index.jsx');
const flush = async () => { for (let i = 0; i < 30; i++) await new Promise((res) => setImmediate(res)); await new Promise((res) => setTimeout(res, 5)); for (let i = 0; i < 10; i++) await new Promise((res) => setImmediate(res)); };
const check = (name, ok, detail = '') => console.log(ok ? `ok ${name}` : `FAIL ${name} ${detail}`);

// the "Changing the desktop style" overlay themes.use shows animates with requestAnimationFrame (lord-server has it)
globalThis.requestAnimationFrame ||= (fn) => setTimeout(() => fn(Date.now()), 16);
globalThis.cancelAnimationFrame ||= (id) => clearTimeout(id);
const D = { id: 1, name: 'LordOS', x: 0, y: 0, w: 1920, h: 1080, scale: 100, main: true };
lord.screen.displays = [D]; lord.screen.width = 1920; lord.screen.height = 1080; globalThis.__lordScreen();
sdk.settings.set({ welcomeShown: true });
// Mail as the session knows it: a built-in isolated app (its windows come from its own process, lord-server announces them)
sdk.registerBuiltinApp({ id: 'mail', name: 'Mail', version: '1.0.0', system: true, isolated: true, Component: () => null });
rt.render(React.createElement(() => globalThis.__shellElement));
await flush();

const byS = (sid) => sdk.windows.get().find((x) => x.args?.surface === sid) || null;
const MAIN = 61, COMPOSE = 62, OTHER = 63;
globalThis.__lordWayland(MAIN, 'map', { width: 900, height: 600, appId: 'mail', title: 'mail' });
globalThis.__lordWayland(COMPOSE, 'map', { width: 700, height: 500, appId: 'mail', title: 'mail' });
globalThis.__lordWayland(OTHER, 'map', { width: 640, height: 420, appId: 'org.example.Plain', title: 'Plain' });
await flush();
globalThis.__lordWayland(COMPOSE, 'title', { title: 'Borrador RC1 sobrevive' });
await flush();
const nameEn = sdk.appName(sdk.getApp('mail'));
check('the main window is titled with the app\'s name', byS(MAIN)?.title === nameEn, byS(MAIN)?.title);
check('the compose window is titled with its subject', byS(COMPOSE)?.title === 'Borrador RC1 sobrevive', byS(COMPOSE)?.title);

// RC1-04: a live change of language
sdk.locale.set({ ...sdk.locale.get(), lang: 'es', region: 'AR' });
await flush();
check('after a change of language: the compose window keeps its subject', byS(COMPOSE)?.title === 'Borrador RC1 sobrevive', byS(COMPOSE)?.title);
check('after a change of language: the main window has the app\'s name in the new language', byS(MAIN)?.title === sdk.appName(sdk.getApp('mail')), byS(MAIN)?.title);
// the app titles the window with its id again: the app's name
globalThis.__lordWayland(COMPOSE, 'title', { title: 'mail' });
await flush();
check('a window titled with its app id again: the app\'s name', byS(COMPOSE)?.title === sdk.appName(sdk.getApp('mail')), byS(COMPOSE)?.title);
globalThis.__lordWayland(COMPOSE, 'title', { title: 'Borrador RC1 sobrevive' });
sdk.locale.set({ ...sdk.locale.get(), lang: 'en', region: 'US' });
await flush();
check('back to English: the compose window still keeps its subject', byS(COMPOSE)?.title === 'Borrador RC1 sobrevive', byS(COMPOSE)?.title);

// RC1-06: the compose window and the plain Linux window minimized, then a theme switch through the SDK's own themes.use
sdk.wm.minimize(byS(COMPOSE).id);
sdk.wm.minimize(byS(OTHER).id);
await flush();
lord.themes = {
  list: () => [{ id: 'default', name: 'Flow', current: theme === 'default' }, { id: 'classic', name: 'Classic', current: theme !== 'default' }],
  use: () => true,
};
const to = theme === 'default' ? 'classic' : 'default';
check('themes.use switches', sdk.themes.use(to, { discard: true }) === true);
const saved = sdk.settings.get().themeMinimized;
check('themes.use saved which connected windows were minimized', Array.isArray(saved) && saved.includes(`s:${COMPOSE}`) && saved.includes(`s:${OTHER}`) && !saved.includes(`s:${MAIN}`),
  JSON.stringify(saved));

// the new context: no windows yet; it reads the saved order once (reopenAfterThemeSwitch), then lord-server announces
// the windows that stayed connected (wl_remap_all)
for (const w of [...sdk.windows.get()]) sdk.wm.close(w.id, true);
await flush();
startThemeStack();
check('read once: the setting is emptied', sdk.settings.get().themeMinimized == null, JSON.stringify(sdk.settings.get().themeMinimized));
for (const [sid, appId, title] of [[MAIN, 'mail', 'mail'], [COMPOSE, 'mail', 'Borrador RC1 sobrevive'], [OTHER, 'org.example.Plain', 'Plain']]) {
  globalThis.__lordWayland(sid, 'map', { width: 700, height: 500, appId, title });
  await flush();
}
check('after the switch: the minimized compose window is minimized again', byS(COMPOSE)?.minimized === true, JSON.stringify(byS(COMPOSE)));
check('after the switch: the minimized Linux window is minimized again', byS(OTHER)?.minimized === true);
check('after the switch: the main window, shown before, is shown', !!byS(MAIN) && !byS(MAIN).minimized);
check('after the switch: the compose window keeps its subject', byS(COMPOSE)?.title === 'Borrador RC1 sobrevive', byS(COMPOSE)?.title);
// once: the same surface shown and announced again later (a new map) is not minimized by the old list
sdk.wm.focus(byS(COMPOSE).id);
globalThis.__lordWayland(COMPOSE, 'unmap', {});
globalThis.__lordWayland(COMPOSE, 'map', { width: 700, height: 500, appId: 'mail', title: 'Borrador RC1 sobrevive' });
await flush();
check('a later map of the same surface is not minimized again', !!byS(COMPOSE) && !byS(COMPOSE).minimized);
process.exit(0);
