// driver.js — goes after the theme bundle in tests/app_scene_headless.sh window_buttons_headless_scene (0.8.9.6.4): the
// title bar's four button sizes, Title bar height and the tiling menu on the maximize button, drawn by lord-server in
// any official theme, with a screenshot of each step:
//   1–4   Small, Normal, Large, Extra large: a focused and an unfocused window (Characters, Calculator)
//   5–7   Title bar height at the Normal size: the minimum, Default, the maximum
//   8     the tiling menu, opened by resting the pointer on the maximize button
//   9     the same on a maximized window (Return to Previous Size)
//   10    Settings → Appearance → Style settings → Windows: the size row, the height row, the four-size preview, the switch
// Run it in every official theme, in en (dark) and ar (light, right to left). Each step says "done" or "missing".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const click = (id) => { const b = box(id); const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); };
  const lastTextId = (label) => { let out = null; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out = id; } return out; };
  const startsId = (pre) => { for (const [raw, s] of P.texts) if (s.startsWith(pre)) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const shownTexts = () => { const out = []; for (const [raw, s] of P.texts) { const id = P.parent.get(raw); if (id && box(id)) out.push(s); } return out; };
  const has = (s) => shownTexts().includes(s);
  // the host tree, as Hands reads it (accessible names and roles are props, never sent to lord-server)
  const rt = globalThis.__lordos.require('@lordos/runtime');
  const nodes = (top) => {
    const out = [];
    const walk = (n, inside) => { if (!n) return; const now = inside || !top || n.id === top; if (now && n.props) out.push(n); for (let c = n.first; c; c = c.next) walk(c, now); };
    for (const r of rt.hostRoots()) walk(r.node, false);
    return out;
  };
  // the maximize button of a window (its accessible name: Maximize, or Restore), and what watches the pointer over it
  const maxNode = (winId) => {
    const names = [sdk.t('shell.classic.maximize'), sdk.t('shell.classic.restore')];
    return nodes(sdk.wm.frameNode(winId)).filter((n) => n.props.accessibilityRole === 'button' && names.includes(n.props.accessibilityLabel) && box(n.id)).pop() || null;
  };
  const maxButton = (winId) => maxNode(winId)?.id || null;
  const sensorOf = (winId) => { for (let c = maxNode(winId)?.first; c; c = c.next) if (c.props?.accessibilityRole === 'none') return c.id; return null; };
  const named = (label) => nodes(0).filter((n) => n.props.accessibilityLabel === label && box(n.id)).pop()?.id || null;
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
  const win = (app) => (sdk.windows.get() || []).find((x) => x.app === app);
  const open = async (app, args) => {
    sdk.wm.open(app, args ? { args } : undefined);
    for (let i = 0; i < 20 && !win(app); i++) await sleep(250);
    await sleep(1200);
    step(`open ${app}`, !!win(app));
    return win(app);
  };
  const place = (w, fx, fy, fw, fh) => {
    const W = lord.screen.width, H = lord.screen.height;
    if (w) sdk.wm.setFrame(w.id, { x: Math.round(W * fx), y: Math.round(H * fy), w: Math.round(W * fw), h: Math.round(H * fh) });
  };
  const hoverMax = async (w) => {
    const btn = maxButton(w.id), s = btn ? sensorOf(w.id) : null;
    if (!s) return false;
    const b = box(btn);
    ev('move', 0, 4, lord.screen.height - 4);
    ev('move', s, b[0] + b[2] / 2, b[1] + b[3] / 2);
    await sleep(900);
    return sdk.maximizeMenu.get()?.id === w.id;
  };
  (async () => {
    try {
      await sleep(3500);
      const me = sdk.runningTheme().id, own = sdk.themeTitleBar();
      log(`screen ${lord.screen.width}x${lord.screen.height} direction ${sdk.direction()} theme ${me} bar ${own}`);
      const ch = await open('characters');
      const calc = await open('calculator');
      place(ch, 0.05, 0.1, 0.56, 0.6);
      place(calc, 0.66, 0.16, 0.26, 0.56);
      if (ch) sdk.wm.focus(ch.id);
      for (const size of sdk.WINDOW_BUTTON_SIZES) {
        sdk.settings.set({ windowButtonSize: size });
        await sleep(700);
        const h = sdk.titleBarHeight(own, size, null);
        step(`${size}: the bar is ${h} px and the frame knows`, sdk.windowChrome().h >= h && sdk.windowChrome().h <= h + 4 && !!maxButton(ch.id) && box(maxButton(ch.id))[3] <= h);
        await shot(`size-${size}`);
      }
      sdk.settings.set({ windowButtonSize: 'normal' });
      const r = sdk.titleBarRange(own, 'normal');
      for (const [what, px] of [['min', r.min], ['default', null], ['max', r.max]]) {
        sdk.settings.set(sdk.titleBarHeightPatch(sdk.settings.get(), me, px));
        await sleep(700);
        const h = px == null ? r.def : px;
        step(`height ${what}: the bar is ${h} px`, sdk.windowChrome().h >= h && sdk.windowChrome().h <= h + 4 && box(maxButton(ch.id))[3] <= h);
        await shot(`height-${what}-${h}px`);
      }
      sdk.settings.set(sdk.titleBarHeightPatch(sdk.settings.get(), me, null));
      await sleep(500);
      // the tiling menu, by resting the pointer on the maximize button
      step('resting on the maximize button opens the tiling menu', await hoverMax(ch));
      step('...with Move & Resize and Fill & Arrange', has(sdk.t('shell.window.moveResize')) && has(sdk.t('shell.window.fillArrange')) && has(sdk.t('shell.window.fullScreen')));
      step('...its entries have names', !!named(sdk.t('shell.window.zone.left')) && !!named(sdk.t('shell.window.arrange.quarters')) && !!named(sdk.t('shell.window.fill')));
      const panel = named(sdk.t('shell.window.tiling')), pb = panel ? box(panel) : null, bb = box(maxButton(ch.id));
      step('...the panel is inside the screen, under the button', !!pb && pb[0] >= 0 && pb[0] + pb[2] <= lord.screen.width && pb[1] >= bb[1] + bb[3]
        && pb[0] <= bb[0] + bb[2] && pb[0] + pb[2] >= bb[0], pb ? pb.join(',') : '');
      await shot('menu');
      // a plain click on the button, with the menu open: maximized as always
      const sb = sensorOf(ch.id);
      click(sb);
      await sleep(900);
      step('a plain click still maximizes, and closes the menu', !!sdk.wm.get(ch.id).maximized && !sdk.maximizeMenu.get());
      step('maximized: the menu opens again', await hoverMax(sdk.wm.get(ch.id)));
      step('...with Return to Previous Size', has(sdk.t('shell.window.previousSize')));
      await shot('menu-maximized');
      const prev = named(sdk.t('shell.window.previousSize'));
      if (prev) click(prev);
      await sleep(900);
      step('Return to Previous Size puts the window back', !sdk.wm.get(ch.id).maximized && !sdk.maximizeMenu.get());
      // Settings → Appearance → Style settings → Windows
      for (const x of sdk.windows.get() || []) sdk.wm.close(x.id);
      await sleep(700);
      const st = await open('settings', { section: 'appearance' });
      if (st) { sdk.wm.setFrame(st.id, { x: 40, y: 40, w: Math.min(1200, lord.screen.width - 80), h: lord.screen.height - 120 }); }
      await sleep(1800);
      const gear = startsId('⚙');
      if (gear) { click(gear); await sleep(1300); }
      const tab = lastTextId(sdk.t('settings.appearance.tab.windows'));
      if (tab) { click(tab); await sleep(1000); }
      const T = (k, v) => sdk.t(`settings.${k}`, v);
      step('Settings: the four sizes, smallest first', ['small', 'normal', 'large', 'xlarge'].every((k) => has(T(`dock.windows.sizes.${k}`))));
      step('Settings: Title bar height with Default', has(T('dock.windows.height')) && has(T('dock.windows.heightDefault', { n: r.def })) && has(T('dock.windows.heightReset')));
      step('Settings: the preview says each size\'s height', sdk.WINDOW_BUTTON_SIZES.every((v) => has(T('dock.windows.heightPx', { n: sdk.titleBarDefault(own, v) }))));
      step('Settings: the maximize button\'s switch', has(T('dock.maxMenu.label')));
      await shot('settings-windows');
    } catch (e) {
      log(`error missing (${e && e.message})`);
    }
    log('done');
  })();
})();
