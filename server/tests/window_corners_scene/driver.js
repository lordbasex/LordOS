// driver.js — goes after the theme bundle in tests/app_scene_headless.sh window_corners_scene (a test tool, never shipped).
// A window's corners through maximize and restore (0.8.9.6.3 QA): the Terminal (a transparent app) and a Linux window
// that draws its own frame (client.sh: build/deco-client csd, like Chrome with its tabs in the title bar), each placed,
// maximized with its maximize button's action, restored, and the cycle again. Each step logs the frame and the radius
// the frame was drawn with (wm.cornerRadius) and keeps a screenshot. Every window keeps the theme's corners, placed or
// maximized, flush with the screen's edges or not (2026-11-29: "redondear según el tema"); only fullscreen is square.
// Lines start with "APP-SCENE" in the shell log; "missing" fails the scene.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(900);
    let ok = false;
    try {
      const id = await sdk.media.screenshot('screenshots');
      const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
      ok = !!(r && r.ok !== false);
    } catch (e) { log(`shot ${n} ${name} error ${e && e.message}`); }
    step(`shot ${n} ${name}`, ok);
  };
  const find = (pick) => (sdk.windows.get() || []).find(pick);
  const W = () => lord.screen.width, H = () => lord.screen.height;
  // the radius the frame was drawn with, checked against the rule above. `themeR`: the Terminal's when placed (the
  // theme's own frame); a theme that rounds only some corners (Luna's top ones) notes 0 there, and is only held to
  // giving every window the same.
  let themeR = null;
  const check = (label, w) => {
    const f = sdk.wm.frame(w);
    const r = sdk.wm.cornerRadius(w.id);
    const flush = f.x <= 0 || f.y <= 0 || f.x + f.w >= W() || f.y + f.h >= H();
    log(`STATE ${label} frame ${Math.round(f.x)},${Math.round(f.y)},${Math.round(f.w)},${Math.round(f.h)} maximized ${!!w.maximized} flush ${flush} csd ${!!w.args?.csd} radius ${r}`);
    if (themeR === null) themeR = r;
    if (!w.maximized) step(`${label}: the theme's corners`, r === themeR, `radius ${r}, the theme's ${themeR}`);
    else step(`${label}: maximized keeps the theme's corners${flush ? ' (flush with an edge)' : ''}`, r === themeR, `radius ${r}, the theme's ${themeR}`);
  };
  const cycle = async (name, pick) => {
    let w = find(pick);
    if (!w) return;
    sdk.wm.setFrame(w.id, { x: Math.round(W() * 0.22), y: Math.round(H() * 0.2), w: Math.round(W() * 0.5), h: Math.round(H() * 0.5) });
    await sleep(800);
    check(`${name} placed`, find(pick)); await shot(`${name}-placed`);
    for (const k of [1, 2]) {
      w = find(pick); sdk.wm.focus(w.id); sdk.wm.toggleMaximize(w.id); await sleep(900);
      check(`${name} maximized-${k}`, find(pick)); await shot(`${name}-maximized-${k}`);
      w = find(pick); sdk.wm.focus(w.id); sdk.wm.toggleMaximize(w.id); await sleep(900);
      check(`${name} restored-${k}`, find(pick)); await shot(`${name}-restored-${k}`);
    }
  };
  (async () => {
    try {
      await sleep(3500);
      const term = (x) => x.app === 'terminal';
      sdk.wm.open('terminal');
      for (let i = 0; i < 20 && !find(term); i++) await sleep(250);
      await sleep(1500);
      step('open terminal', !!find(term));
      await cycle('terminal', term);
      const t = find(term);
      if (t) sdk.wm.minimize(t.id);
      // the Linux window that draws its own frame (client.sh)
      const csd = (x) => x.app === 'linux' && !!x.args?.csd;
      for (let i = 0; i < 40 && !find(csd); i++) await sleep(250);
      step('a Linux window with its own frame', !!find(csd));
      await cycle('csd', csd);
    } catch (e) {
      log(`error missing (${e && e.message})`);
    }
    log('done');
  })();
})();
