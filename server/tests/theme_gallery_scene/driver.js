// driver.js — goes after the theme bundle (an official theme) or after LordOS's theme host (a community theme) in
// tests/theme_gallery_headless.sh (a test tool, never shipped). The gallery of real pictures of a theme for lordos.org
// and the theme repositories (0.8.9.6.3), in the mode the run asks for, with a demo identity (pre.js):
//   1 desktop    the clean desktop with the theme's own wallpaper
//   2 launcher   its launcher, start menu or app search (❖ tapped, through the test hooks)
//   3 panel      its quick settings, control center or notifications (a click or keys, plans.json)
//   4 files      Files on Pictures (icons) and the Text Editor with a short document
//   5 apps       Photos, Notes and the Calculator (dark.png and light.png, the cover, stay Settings → Appearance)
// The input steps are made by conduct.py over lord-server-test's hooks (a real pointer and keyboard): the driver logs
// "APP-SCENE need <step> <n>" and waits for conduct.py's answer (the file ~/.scene-go-<n>). Lines start with "APP-SCENE";
// each check says "done" or "missing", and "done" ends it.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok) => log(`${what} ${ok ? 'done' : 'missing'}`);
  const home = lord.fs.home();
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(1500);
    let ok = false;
    try {
      const id = await sdk.media.screenshot('screenshots');
      const r = id ? await sdk.media.saveImage(id, `${home}/shot-${n}.png`, { format: 'png' }) : null;
      ok = !!(r && r.ok !== false);
    } catch (e) { log(`shot ${n} ${name} error ${e && e.message}`); }
    step(`shot ${n} ${name}`, ok);
  };
  const seen = (f) => { try { return !!lord.fs.stat(f); } catch (e) { return false; } };
  // conduct.py does the step's input and answers; the picture waits for what it opened to draw
  let k = 0;
  const need = async (what, settle = 1800) => {
    k++;
    log(`need ${what} ${k}`);
    let ok = false;
    for (let i = 0; i < 100 && !(ok = seen(`${home}/.scene-go-${k}`)); i++) await sleep(150);
    step(`input ${what}`, ok);
    await sleep(settle);
    return ok;
  };
  const win = (app) => (sdk.windows.get() || []).find((x) => x.app === app);
  const open = async (app, args) => {
    sdk.wm.open(app, args ? { args } : undefined);
    for (let i = 0; i < 24 && !win(app); i++) await sleep(250);
    await sleep(1800);
    const w = win(app);
    step(`open ${app}`, !!w);
    return w;
  };
  const place = (w, fx, fy, fw, fh) => {
    const W = lord.screen.width, H = lord.screen.height;
    if (w) sdk.wm.setFrame(w.id, { x: Math.round(W * fx), y: Math.round(H * fy), w: Math.round(W * fw), h: Math.round(H * fh) });
  };
  const closeAll = async () => { for (const x of sdk.windows.get() || []) sdk.wm.close(x.id); await sleep(900); };
  (async () => {
    try {
      await sleep(4500);
      log(`theme ${sdk.themes.current()} mode ${sdk.settings.get().mode} screen ${lord.screen.width}x${lord.screen.height} wallpaper ${sdk.themeDefaultWallpaper()}`);
      await need('park', 800);
      await shot('desktop');
      await need('launcher', 2200);
      await shot('launcher');
      await need('dismiss', 1200);
      await need('panel', 2200);
      await shot('panel');
      await need('dismiss', 1200);
      await need('park', 300);
      const f = await open('files', { path: `${home}/Pictures`, view: 'icons', nonce: Date.now() });
      const ed = await open('editor', { path: `${home}/Documents/welcome.md` });
      place(f, 0.06, 0.12, 0.52, 0.64);
      place(ed, 0.5, 0.2, 0.42, 0.62);
      if (ed) sdk.wm.focus(ed.id);
      await shot('files');
      await closeAll();
      const ph = await open('photos');
      const no = await open('notes');
      const calc = await open('calculator');
      place(ph, 0.05, 0.1, 0.52, 0.66);
      place(no, 0.42, 0.18, 0.34, 0.58);
      place(calc, 0.775, 0.3, 0.19, 0.5);
      if (no) sdk.wm.focus(no.id);
      await shot('apps');
    } catch (e) {
      log(`error missing (${e && e.message})`);
    }
    log('done');
  })();
})();
