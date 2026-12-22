// driver.js — goes after the theme bundle in tests/app_scene_headless.sh dock_click_scene (a test tool, never shipped).
// (GitHub #427) Settings → Desktop & Dock → "Minimize on click" over a real Linux window (client.sh: build/deco-client
// office, a Wayland client): off, a click on its Dock item leaves the app in front as it is; on, the click minimizes it
// and the next click brings it back in front; the menu's Open (toggle: false) never minimizes. In Flow ("default") the
// clicks are real pointer presses on the Dock item (found by its running dot); in Classic and Luna they go through the
// SDK's dockActivate, which their taskbars call. Lines start with "APP-SCENE"; "missing" fails the scene.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const gone = (id) => { for (let x = id, i = 0; x && i < 80; x = P.parent.get(x), i++) if ((P.styles.get(x) || {}).display === 'none') return true; return false; };
  const box = (id) => { try { if (gone(id)) return null; const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const press = async (id) => { const r = box(id); const [x, y] = [r[0] + r[2] / 2, r[1] + r[3] / 2]; ev('move', id, x, y); ev('down', id, x, y, 0); ev('up', id, x, y, 0); await sleep(700); };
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
  const office = (x) => x.app === 'linux' && x.args?.appId === 'libreoffice-writer';
  const win = () => (sdk.windows.get() || []).find(office);
  const minimized = () => !!win()?.minimized;
  const inFront = () => !!win() && sdk.wm.focused() === win().id;
  // Flow's Dock: a running app's 4 px dot hangs from its item, near the bottom edge; the office window is the only app open
  const dockItem = () => {
    const H = lord.screen.height;
    for (const [id, s] of P.styles) {
      if (s.width !== 4 || s.height !== 4 || s.borderRadius !== 2) continue;
      const b = box(id);
      if (b && b[1] > H - 120) return P.parent.get(id);
    }
    return null;
  };
  (async () => {
    try {
      await sleep(3500);
      for (let i = 0; i < 60 && !win(); i++) await sleep(250);
      step('the Linux window', !!win());
      if (!win()) { log('done'); return; }
      const theme = sdk.runningTheme().id;
      log(`STATE theme ${theme}`);
      const entry = () => ({ id: sdk.dockIdOfWindow(win()), launcherId: '', windows: (sdk.windows.get() || []).filter(office) });
      const real = theme === 'default';
      const item = real ? dockItem() : null;
      if (real) step('its Dock item', !!item && !!box(item));
      const click = async () => { if (real && item) await press(item); else { sdk.dockActivate(entry()); await sleep(700); } };
      sdk.wm.focus(win().id);
      await sleep(800);
      step('it is in front', inFront(), String(sdk.wm.focused()));
      step('the theme follows Minimize on click', sdk.runningTheme().supports?.includes('dockClickMinimize') === true);
      await click();
      step('off (the default): a click leaves it in front', !minimized() && inFront());
      sdk.settings.set({ dockClickMinimize: true });
      await sleep(700);
      sdk.dockActivate(entry(), { toggle: false });
      await sleep(700);
      step('on, the menu\'s Open: never minimizes', !minimized() && inFront());
      await click();
      step('on: a click minimizes the app in front', minimized(), String(sdk.wm.focused()));
      await shot('minimized');
      await click();
      step('on, again: it comes back in front', !minimized() && inFront(), String(sdk.wm.focused()));
      await shot('restored');
      sdk.settings.set({ dockClickMinimize: false });
      await sleep(700);
      await click();
      step('off again: a click leaves it in front', !minimized() && inFront());
    } catch (e) {
      step('no error', false, e && e.message);
    }
    log('done');
  })();
})();
