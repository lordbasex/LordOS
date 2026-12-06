// driver.js — goes after the theme bundle in tests/app_scene_headless.sh cube_flat_scene (a test tool, never shipped):
// the CPU path's desktop cube (sdk/cubeflat.js), which a desktop switch runs when the person chose the cube and
// lord-server composes on the CPU (this scene runs with LORD_GPU=0, so lord.cube can't draw the 3D one).
//   1 the setting on, two desktops with two windows each; a switch to the next desktop with the clock held at a
//     quarter, half and three quarters of the turn: a screenshot each, both faces drawn (the leaving one too)
//   2 the clock let go: the leaving desktop's windows are hidden again and the arriving ones at rest
//   3 a device too slow for it (a clock 2.5 times too fast: 40 ms frames): the switch ends at once, and the next one slides
// Run it in en, es and ar (right to left the turn is mirrored). The theme's "supports" gets "cube" here, as the Cube
// theme lists it (no official theme in this tree lists it yet). Lines start with "APP-SCENE" in the shell log.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
    let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(700);
    let ok = false;
    try {
      const id = await sdk.media.screenshot('screenshots');
      const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
      ok = !!(r && r.ok !== false);
    } catch (e) { log(`shot ${n} ${name} error ${e && e.message}`); }
    step(`shot ${n} ${name}`, ok);
  };
  const win = (app) => (sdk.windows.get() || []).find((x) => x.app === app);
  const open = async (app) => {
    sdk.wm.open(app);
    for (let i = 0; i < 20 && !win(app); i++) await sleep(250);
    await sleep(1200);
    const w = win(app);
    step(`open ${app}`, !!w);
    return w;
  };
  const place = (w, fx, fy, fw, fh) => {
    const W = lord.screen.width, H = lord.screen.height;
    if (w) sdk.wm.setFrame(w.id, { x: Math.round(W * fx), y: Math.round(H * fy), w: Math.round(W * fw), h: Math.round(H * fh) });
  };
  // drawn: the window's frame node isn't display: none (lord.getLayout keeps a hidden node's last box, so pre.js records
  // the styles); turned: the squeeze set a scale on its effect node
  const styleOf = (id) => globalThis.__sceneStyles.get(id) || {};
  const shown = (w) => { const inner = w && sdk.wm.frameNode(w.id); const outer = inner && globalThis.__sceneParent.get(inner); return !!outer && styleOf(outer).display !== 'none'; };
  const turned = (w) => { const inner = w && sdk.wm.frameNode(w.id); const s = inner ? styleOf(inner) : {}; return typeof s.scaleX === 'number' && s.scaleX < 0.999; };
  const real = globalThis.__sceneRealNow;
  const hold = () => { globalThis.__sceneClock = real(); return globalThis.__sceneClock; };
  const release = () => { delete globalThis.__sceneClock; globalThis.__sceneClock = null; };
  // a switch that isn't looked at: the clock held, then moved past the turn (frames 0 ms apart: never "slow", whatever
  // this headless renderer's speed while windows open)
  const jump = async (d) => {
    const t = hold();
    sdk.switchDesktop(d);
    await sleep(120);
    globalThis.__sceneClock = t + 5000;
    await sleep(150);
    release();
    await sleep(500);
  };
  (async () => {
    try {
      await sleep(3500);
      sdk.settings.set({ desktopEffect: 'cube' });
      const rt = sdk.runningTheme();
      if (Array.isArray(rt.supports) && !rt.supports.includes('cube')) rt.supports.push('cube');
      step('the running theme says cube', Array.isArray(rt.supports) && rt.supports.includes('cube'), rt.id);
      step('no 3D cube on the CPU path', !(lord.cube && lord.cube.available && lord.cube.available().ok));
      log(`screen ${lord.screen.width}x${lord.screen.height} direction ${sdk.direction()}`);
      sdk.setDesktopCount(2);
      const [d1, d2] = sdk.desktopList.get();
      step('two desktops', d1 != null && d2 != null);
      await jump(d1);
      const ed = await open('editor'), calc = await open('calculator');
      place(ed, 0.06, 0.1, 0.5, 0.6);
      place(calc, 0.62, 0.18, 0.28, 0.6);
      await jump(d2);
      const ch = await open('characters'), ck = await open('clock');
      place(ch, 0.1, 0.12, 0.56, 0.66);
      place(ck, 0.6, 0.3, 0.32, 0.5);
      await jump(d1);
      // 1: d1 → d2 with the clock held
      const t0 = hold();
      sdk.switchDesktop(d2);
      for (const p of [0.25, 0.5, 0.75]) {
        globalThis.__sceneClock = t0 + Math.round(260 * p);
        await sleep(250);
        step(`at ${p}: the leaving desktop drawn`, shown(ed) && shown(calc));
        step(`at ${p}: the arriving desktop drawn`, shown(ch) && shown(ck));
        step(`at ${p}: both faces turned`, turned(ed) && turned(calc) && turned(ch) && turned(ck));
        await shot(`turn-${Math.round(p * 100)}`);
      }
      // 2: let it end
      release();
      await sleep(900);
      step('after: the leaving desktop hidden', !shown(ed) && !shown(calc));
      step('after: the arriving desktop at rest', shown(ch) && shown(ck) && !turned(ch) && !turned(ck));
      await shot('after');
      // 3: too slow: the clock runs 2.5 times too fast, so each frame looks 40 ms long instead of 16
      const r0 = real();
      Object.defineProperty(globalThis, '__sceneClock', { configurable: true, get: () => r0 + (real() - r0) * 2.5, set: () => {} });
      sdk.switchDesktop(d1);
      await sleep(400);
      release();
      await sleep(600);
      step('slow: the switch ended, at rest', shown(ed) && !shown(ch) && !turned(ed));
      hold();
      sdk.switchDesktop(d2);
      await sleep(250);
      step('slow: the next switch slides (the leaving desktop not drawn)', !shown(ed) && !shown(calc) && shown(ch), `${shown(ed)} ${shown(calc)} ${shown(ch)} ${turned(ch)}`);
      release();
      await sleep(600);
    } catch (e) {
      log(`error missing (${e && e.message})`);
    }
    log('done');
  })();
})();
