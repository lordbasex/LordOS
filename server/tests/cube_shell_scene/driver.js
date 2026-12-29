// driver.js — goes after the theme bundle in tests/app_scene_headless.sh cube_shell_scene (a test tool, never shipped).
// The Cube theme's own shell (LordOS-themes-official cube/, copied into themes/cube): the three floating pills with the
// face pager (four desktops), the reef (shell button and the arc of bubbles), glass windows, and Settings → Desktop &
// Dock's Desktop cube rows, which show only for a theme that lists "cube". Headless there is no GPU: the cube is supported but not on,
// lord.cube says "cpu" and Settings says why. Run: tests/app_scene_headless.sh cube_shell_scene OUT cube en dark
// (and light, es, ar). Lines start with "APP-SCENE"; "done" ends it. Demo identity (pre.js).
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok) => log(`${what} ${ok ? 'done' : 'missing'}`);
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(1300);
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
  // the reef's bubbles (56 px circles, Reef.jsx) that are drawn: none while it gives way to a window
  const P = globalThis.__appScene;
  const hidden = (id) => { for (let x = id, i = 0; x && i < 80; x = P.parent.get(x), i++) if ((P.styles.get(x) || {}).display === 'none') return true; return false; };
  const bubbles = () => [...P.styles].filter(([id, s]) => s.width === 56 && s.height === 56 && s.borderRadius === 28 && P.parent.has(id) && !hidden(id)).length;
  (async () => {
    try {
      await sleep(3500);
      step('theme is cube', sdk.themes.current() === 'cube');
      step('the running theme supports the cube', sdk.cubeSupported() === true);
      step('the cube is not on (headless, no GPU)', sdk.cubeOn() === false);
      step('available says there is no GPU', !sdk.cubeAvailable().ok && sdk.cubeAvailable().why === 'cpu');
      sdk.setDesktopCount(4);
      await sleep(600);
      step('four desktops', sdk.desktopList.get().length === 4);
      await shot('desktop');
      const ed = await open('editor');
      const calc = await open('calculator');
      place(ed, 0.08, 0.12, 0.5, 0.6);
      place(calc, 0.62, 0.16, 0.24, 0.55);
      if (ed) sdk.wm.focus(ed.id);
      await shot('windows');
      step('the reef shows with the windows above it', bubbles() > 1);
      place(ed, 0.2, 0.3, 0.6, 0.69);
      await sleep(1500);
      step('a window over the reef hides it', bubbles() === 0);
      await shot('covered');
      place(ed, 0.08, 0.12, 0.5, 0.6);
      await sleep(1500);
      step('and it comes back when the window leaves', bubbles() > 1);
      // a switch with the cube chosen but not available: the usual switch, no error
      sdk.settings.set({ desktopEffect: 'cube' });
      sdk.switchDesktop(sdk.desktopList.get()[1]);
      await sleep(500);
      step('switched without the cube', sdk.activeDesktop.get() === sdk.desktopList.get()[1]);
      await shot('desktop-2');
      sdk.switchDesktop(sdk.desktopList.get()[0]);
      await sleep(400);
      for (const x of sdk.windows.get() || []) sdk.wm.close(x.id);
      await sleep(600);
      const s = await open('settings', { section: 'dock', nonce: 1 });
      place(s, 0.12, 0.08, 0.62, 0.82);
      await shot('settings-cube');
    } catch (e) {
      log(`error missing (${e && e.message})`);
    }
    log('done');
  })();
})();
