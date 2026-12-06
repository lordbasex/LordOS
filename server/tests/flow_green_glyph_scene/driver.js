// driver.js — goes after the theme bundle in tests/app_scene_headless.sh flow_green_glyph_scene (0.8.10, Flow): the
// green light's tiling glyph at each button size, with a screenshot of each step:
//   1–8   Small, Normal, Large, Extra large: the lights at rest, then with the pointer on the group (every glyph shows)
//         on a focused window, with an unfocused one beside it
//   9     the pointer resting on the green light itself: its glyph and the tiling menu under it
// Each shot logs where the focused window's lights are ("lights x y w h"), so the pictures can be cut to them. Run it
// with the default theme, dark and light, and in ar (the lights at the end of the bar).
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const rt = globalThis.__lordos.require('@lordos/runtime');
  const nodes = (top) => {
    const out = [];
    const walk = (n, inside) => { if (!n) return; const now = inside || n.id === top; if (now && n.props) out.push(n); for (let c = n.first; c; c = c.next) walk(c, now); };
    for (const r of rt.hostRoots()) walk(r.node, false);
    return out;
  };
  const NAMES = () => ({ close: sdk.t('shell.classic.close'), minimize: sdk.t('shell.classic.minimize'), maximize: [sdk.t('shell.classic.maximize'), sdk.t('shell.classic.restore')] });
  const button = (winId, which) => {
    const want = NAMES()[which];
    return nodes(sdk.wm.frameNode(winId)).filter((n) => n.props.accessibilityRole === 'button' && (Array.isArray(want) ? want.includes(n.props.accessibilityLabel) : n.props.accessibilityLabel === want) && box(n.id)).pop() || null;
  };
  const sensorOf = (winId) => { for (let c = button(winId, 'maximize')?.first; c; c = c.next) if (c.props?.accessibilityRole === 'none') return c.id; return null; };
  // the three lights' box together
  const lights = (winId) => {
    const bs = ['close', 'minimize', 'maximize'].map((k) => button(winId, k)).filter(Boolean).map((n) => box(n.id));
    if (bs.length !== 3) return null;
    const x0 = Math.min(...bs.map((b) => b[0])), y0 = Math.min(...bs.map((b) => b[1]));
    const x1 = Math.max(...bs.map((b) => b[0] + b[2])), y1 = Math.max(...bs.map((b) => b[1] + b[3]));
    return [x0, y0, x1 - x0, y1 - y0].map(Math.round);
  };
  let n = 0;
  const shot = async (name, winId) => {
    n++;
    await sleep(900);
    const l = lights(winId);
    if (l) log(`lights ${n} ${l.join(' ')}`);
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
    step(`open ${app}`, !!win(app));
    return win(app);
  };
  const place = (w, fx, fy, fw, fh) => {
    const W = lord.screen.width, H = lord.screen.height;
    if (w) sdk.wm.setFrame(w.id, { x: Math.round(W * fx), y: Math.round(H * fy), w: Math.round(W * fw), h: Math.round(H * fh) });
  };
  const away = () => ev('move', 0, 4, lord.screen.height - 4);
  const center = (id) => { const b = box(id); return [b[0] + b[2] / 2, b[1] + b[3] / 2]; };
  (async () => {
    try {
      await sleep(3500);
      log(`screen ${lord.screen.width}x${lord.screen.height} direction ${sdk.direction()} theme ${sdk.runningTheme().id}`);
      const calc = await open('calculator');
      const ch = await open('characters');
      place(calc, 0.55, 0.12, 0.3, 0.5);
      place(ch, 0.08, 0.12, 0.42, 0.5);
      if (ch) sdk.wm.focus(ch.id);
      for (const size of sdk.WINDOW_BUTTON_SIZES) {
        sdk.settings.set({ windowButtonSize: size });
        away();
        await sleep(700);
        await shot(`${size}-idle`, ch.id);
        // on the close light: the whole group shows its glyphs, and nothing opens
        const c = button(ch.id, 'close');
        if (c) { const [x, y] = center(c.id); ev('move', c.id, x, y); }
        await shot(`${size}-hover`, ch.id);
        step(`${size}: no tiling menu from the close light`, !sdk.maximizeMenu.get());
      }
      sdk.settings.set({ windowButtonSize: 'normal' });
      away();
      await sleep(700);
      const s = sensorOf(ch.id), m = button(ch.id, 'maximize');
      if (s && m) { const [x, y] = center(m.id); ev('move', s, x, y); }
      await sleep(900);
      step('resting on the green light opens the tiling menu', sdk.maximizeMenu.get()?.id === ch.id);
      await shot('normal-green-menu', ch.id);
      away();
    } catch (e) {
      log(`error missing (${e && e.message})`);
    }
    log('done');
  })();
})();
