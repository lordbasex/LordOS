// driver.js — goes after the theme bundle in tests/app_scene_headless.sh theme_shots_scene (a test tool, never shipped).
// The pictures of a theme for its README and the site (0.8.9.6.3): the desktop with the theme's own wallpaper (theme.json
// "wallpaper": { "id" }, shown because this session never chose one) and two app windows, Settings → Appearance in front
// and the Calculator behind, in the mode the run asks for (dark or light). A theme whose picture is in the wallpaper
// catalog (Luna) shows the copy it bundles, since a headless session has no catalog store. Demo identity (pre.js).
// Lines start with "APP-SCENE"; "done" ends it.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok) => log(`${what} ${ok ? 'done' : 'missing'}`);
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(1200);
    let ok = false;
    try {
      const id = await sdk.media.screenshot('screenshots');
      const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
      ok = !!(r && r.ok !== false);
    } catch (e) { log(`shot ${n} ${name} error ${e && e.message}`); }
    step(`shot ${n} ${name}`, ok);
  };
  const win = (app) => (sdk.windows.get() || []).find((x) => x.app === app);
  const open = async (app, args) => {
    sdk.wm.open(app, args ? { args } : undefined);
    for (let i = 0; i < 20 && !win(app); i++) await sleep(250);
    await sleep(1500);
    const w = win(app);
    step(`open ${app}`, !!w);
    return w;
  };
  const place = (w, fx, fy, fw, fh) => {
    const W = lord.screen.width, H = lord.screen.height;
    if (w) sdk.wm.setFrame(w.id, { x: Math.round(W * fx), y: Math.round(H * fy), w: Math.round(W * fw), h: Math.round(H * fh) });
  };
  (async () => {
    try {
      await sleep(3500);
      const def = sdk.themeDefaultWallpaper();
      log(`theme ${sdk.themes.current()} wallpaper ${def} mode ${sdk.settings.get().mode}`);
      const calc = await open('calculator');
      const s = await open('settings', { section: 'appearance', nonce: 1 });
      place(calc, 0.62, 0.2, 0.26, 0.56);
      place(s, 0.1, 0.1, 0.6, 0.72);
      if (s) sdk.wm.focus(s.id);
      await shot('app');
    } catch (e) {
      log(`error missing (${e && e.message})`);
    }
    log('done');
  })();
})();
