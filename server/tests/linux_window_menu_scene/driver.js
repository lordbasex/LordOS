// driver.js — goes after the theme bundle in tests/app_scene_headless.sh linux_window_menu_scene (a test tool, never
// shipped). (0.8.9.6.3) "Linux apps: one menu bar", in the theme given: a Linux office window (client.sh: build/deco-client
// office, app id libreoffice-writer, drawing its own menu bar) gets no LordOS menu row, so only its own menus show;
// Alt+Space opens the window menu (from the keyboard, its first row lit); "Show LordOS's menu row in this app" brings
// the row back for that app and takes it away again; and a window with its own title bar (a GNOME header bar) asking
// for the window menu (xdg_toplevel.show_window_menu) gets it at the point it asked for. Each step keeps a screenshot.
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
  const office = (x) => x.app === 'linux' && x.args?.appId === 'libreoffice-writer';
  const header = (x) => x.app === 'linux' && x.args?.appId === 'org.gnome.TextEditor';
  const theme = () => sdk.runningTheme().windowMenu;
  (async () => {
    try {
      await sleep(3500);
      for (let i = 0; i < 60 && !find(office); i++) await sleep(250);
      let w = find(office);
      step('the office window', !!w);
      if (!w) { log('done'); return; }
      log(`STATE theme ${sdk.runningTheme().id} declared ${theme().declared} openers ${theme().openers.join(',')}`);
      sdk.wm.setFrame(w.id, { x: Math.round(W() * 0.14), y: Math.round(H() * 0.12), w: Math.round(W() * 0.68), h: Math.round(H() * 0.66) });
      sdk.wm.focus(w.id);
      await sleep(900);
      w = find(office);
      step('no LordOS menu row in a Linux app: one menu bar, its own', !sdk.linuxMenuRowShown(w));
      await shot('one-menu-bar');

      // Alt+Space (sdk/shortcuts.js runs openFocusedWindowMenu): the window menu, its first row lit
      step('Alt+Space opens the window menu', sdk.openFocusedWindowMenu());
      await sleep(500);
      w = find(office);
      step('the theme draws it (w.windowMenu, from the keyboard)', !!w.windowMenu && !!w.windowMenu.keys,
        w.windowMenu ? `at ${w.windowMenu.x},${w.windowMenu.y}` : 'none');
      const flavor = sdk.runningTheme().id === 'default' ? 'mac' : 'windows';
      const all = sdk.systemMenuItems(w.id, { flavor }).filter((x) => x !== '-');
      const items = all.map((x) => x.label);
      log(`STATE items ${items.join(' | ')}`);
      step('the per-app row checkbox is in it', items.includes(sdk.t('shell.window.showMenuRow')));
      await shot('window-menu-alt-space');
      // from the keyboard: ↓ to Snap (Tiling in Flow) and → opens its submenu beside it; Escape twice closes both
      const key = (code, name) => { globalThis.__lordKey(code, 1, name, '', '', 0); globalThis.__lordKey(code, 0, name, '', '', 0); };
      const sel = all.filter((x) => !x.disabled);
      const to = sel.findIndex((x) => x.label === sdk.t('shell.window.snap') || x.label === sdk.t('shell.window.tiling'));
      for (let i = 0; i < to; i++) { key(108, 'ArrowDown'); await sleep(60); }
      key(sdk.direction() === 'rtl' ? 105 : 106, sdk.direction() === 'rtl' ? 'ArrowLeft' : 'ArrowRight');
      await shot('window-menu-snap-submenu');
      key(1, 'Escape'); await sleep(200); key(1, 'Escape'); await sleep(400);
      step('Escape closes it', !find(office).windowMenu);
      if (find(office).windowMenu) sdk.wm.closeWindowMenu(w.id);
      await sleep(400);

      // the checkbox: LordOS's row back for this app, then off again
      sdk.setLinuxMenuRow(w, true);
      await sleep(900);
      w = find(office);
      step('"Show LordOS\'s menu row in this app" brings it back', sdk.linuxMenuRowShown(w), sdk.linuxMenuKey(w));
      await shot('row-back-for-this-app');
      sdk.setLinuxMenuRow(w, false);
      await sleep(900);
      step('…and takes it away again', !sdk.linuxMenuRowShown(find(office)));

      // a GNOME header bar asks for the window menu (xdg_toplevel.show_window_menu at 60,18 of its surface)
      for (let i = 0; i < 160 && !(find(header) && find(header).windowMenu); i++) await sleep(250);
      const c = find(header);
      step('a header-bar window', !!c);
      if (c) {
        const f = sdk.wm.frame(c), m = c.windowMenu;
        step('show_window_menu opens the window menu at the point', !!m && Math.abs(m.x - (f.x + 60)) <= 2 && Math.abs(m.y - (f.y + 18)) <= 2,
          m ? `at ${m.x},${m.y}, frame ${Math.round(f.x)},${Math.round(f.y)}` : 'none');
        await shot('show-window-menu');
        sdk.wm.closeWindowMenu(c.id);
      }
    } catch (e) {
      log(`error missing (${e && e.message})`);
    }
    log('done');
  })();
})();
