// driver.js — goes after the theme bundle in tests/app_scene_headless.sh menubar_autohide_headless_scene (a test tool,
// never shipped): Flow's menu bar hidden over a maximized window (settings.menuBar.autohide) in a real headless session.
// The switch off and on with a maximized Text Editor; the pointer at the top edge; a menu keeping the bar; leaving;
// what the capture indicator, Hands' banner, a status item's panel, a notification, the Overview, a see-through bar and
// a Dock on the left do while the bar is hidden; restore; a Linux window (client.sh) maximized and restored. A
// screenshot of each. Every line is a check: "missing" fails the scene. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  // a node's box, or null when it or a node it hangs from is not laid out (display: none; the hidden bar stays mounted)
  const gone = (id) => { for (let n = id, i = 0; n && i < 64; n = P.parent.get(n), i++) if ((P.styles.get(n) || {}).display === 'none') return true; return false; };
  const box = (id) => { try { if (gone(id)) return null; const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const click = (id) => { const b = box(id); if (!b) return false; const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; ev('move', id, x, y); ev('down', id, x, y); ev('up', id, x, y); return true; };
  const pointer = (x, y) => ev('move', 0, x, y);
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
    log(`shot ${n} ${name} ${ok ? 'saved' : 'failed'}`);
  };
  const find = (pick) => (sdk.windows.get() || []).find(pick);
  const frameOf = (w) => { const f = sdk.wm.frame(w); return `${Math.round(f.x)},${Math.round(f.y)},${Math.round(f.w)},${Math.round(f.h)}`; };
  // the bar is on screen when its search glyph is laid out inside the top 28 px
  // the bar's magnifiers, drawn (sdk/controls.jsx SearchGlyph, #589): the box that holds the handle, 6.4 × 1.7
  const searchGlyphs = () => [...P.styles].filter(([id, s]) => s.width === 6.4 && s.height === 1.7 && box(id)).map(([id]) => P.parent.get(id));
  const barY = () => { const ys = searchGlyphs().map((id) => Math.round(box(id)[1])).filter((y) => y >= 0 && y < 28); return ys.length ? ys[0] : null; };
  const barShown = () => barY() !== null;
  const set = (k, v) => sdk.settings.set(k === 'autohide' ? sdk.barHidePatch(sdk.settings.get(), v ? 'maximized' : 'never') : sdk.menuBarPatch(sdk.settings.get(), k, v));
  const down = (x, y) => ev('down', 0, x, y), up = (x, y) => ev('up', 0, x, y);
  const areaKey = () => JSON.stringify(sdk.workAreaOf(sdk.mainDisplay()));
  const W = () => lord.screen.width, H = () => lord.screen.height;
  (async () => {
    try {
      await sleep(3500);
      const ed = (x) => x.app === 'editor';
      sdk.wm.open('editor');
      for (let i = 0; i < 20 && !find(ed); i++) await sleep(250);
      await sleep(1200);
      step('open the Text Editor', !!find(ed));
      // 1. the switch off: maximized, below the bar
      sdk.wm.toggleMaximize(find(ed).id); await sleep(900);
      step('off: the maximized window starts below the bar', sdk.wm.frame(find(ed)).y === 28 && barShown(), frameOf(find(ed)));
      await shot('off-maximized');
      // (control) F10 with the bar shown opens its first menu
      globalThis.__lordKey(68, 1, 'F10', '', 'f10', 0); globalThis.__lordKey(68, 0, 'F10', '', '', 0);
      await sleep(700);
      step('F10 with the bar shown opens its first menu', textIds(sdk.t('shell.menu.about')).length > 0);
      globalThis.__lordKey(68, 1, 'F10', '', 'f10', 0); globalThis.__lordKey(68, 0, 'F10', '', '', 0);
      await sleep(500);
      // 2. the switch on: the window fills to the top, no bar
      pointer(W() / 2, H() / 2);
      const steady = areaKey();
      set('autohide', true); await sleep(1200);
      step('on: the maximized window fills to the top', sdk.wm.frame(find(ed)).y === 0 && sdk.wm.frame(find(ed)).h === sdk.workAreaOf(sdk.mainDisplay()).h + 28, frameOf(find(ed)));
      step('on: the work area is the same as before (only the maximized frame takes the strip)', areaKey() === steady && sdk.workAreaOf(sdk.mainDisplay()).y === 28, areaKey());
      step('on: the bar is not drawn', !barShown(), String(barY()));
      await shot('on-hidden');
      // 3. the pointer at the top edge: after the dwell
      pointer(W() / 2, 0); await sleep(200);
      step('edge: not at the Dock\'s 120 ms', !barShown());
      await sleep(700);
      step('edge: the bar is back over the window', barShown() && sdk.wm.frame(find(ed)).y === 0, `${barY()} frame ${frameOf(find(ed))}`);
      await shot('revealed');
      // 4. a menu keeps it
      const logo = textIds('LordOS')[0] || 0;
      const rtl = sdk.direction() === 'rtl';
      const lordos = (() => { for (const [id, s] of P.styles) { const b = box(id); if (b && b[1] < 28 && (rtl ? b[0] > W() - 60 : b[0] < 60) && s.height === 22) return id; } return 0; })();
      click(lordos || logo); await sleep(400);
      pointer(W() / 2, H() / 2); await sleep(1100);
      step('a menu open keeps the bar', barShown() && textIds(sdk.t('shell.menu.about')).length > 0, `about rows ${textIds(sdk.t('shell.menu.about')).length}`);
      await shot('menu-open');
      globalThis.__lordKey && globalThis.__lordKey(1, 1, 'Escape', '', 'escape', 0);
      globalThis.__lordKey && globalThis.__lordKey(1, 0, 'Escape', '', '', 0);
      await sleep(300);
      if (textIds(sdk.t('shell.menu.about')).length) { click(lordos || logo); await sleep(300); }
      pointer(W() / 2, H() / 2 + 1); await sleep(1100);
      step('the menu closed and the pointer away: it hides', !barShown(), String(barY()));
      await shot('hidden-again');
      // 5. F10 from the keyboard while hidden
      globalThis.__lordKey(68, 1, 'F10', '', 'f10', 0); globalThis.__lordKey(68, 0, 'F10', '', '', 0);
      await sleep(700);
      step('F10 while hidden brings the bar with its first menu', barShown() && textIds(sdk.t('shell.menu.about')).length > 0, `bar shown ${barShown()}, menu rows ${textIds(sdk.t('shell.menu.about')).length}`);
      await shot('f10');
      globalThis.__lordKey(68, 1, 'F10', '', 'f10', 0); globalThis.__lordKey(68, 0, 'F10', '', '', 0);
      await sleep(900);
      // 6. the capture indicator while hidden (a made-up microphone use: only the indicator's store)
      sdk.markDeviceUse('editor', 'microphone', true); await sleep(900);
      const pills = () => [...P.styles].filter(([id, s]) => s.borderRadius === 9 && s.width === 30 && s.height === 18 && box(id)).map(([id]) => id);
      const corner = () => [...P.styles].filter(([id, s]) => s.width === 25.5 && box(id)).length;
      const names = () => textIds(sdk.appName(sdk.getApp('editor'))).length;
      // the capture indicator is a security indicator: with the bar hidden its corner pill is on the display, as on full screen
      step('microphone in use, bar hidden: the corner pill is on screen', !barShown() && pills().length === 0 && corner() === 1, `bar shown ${barShown()}, pills in a bar ${pills().length}, corner pills ${corner()}`);
      { const c = [...P.styles].filter(([id, st]) => st.width === 25.5 && box(id)).map(([id]) => box(id))[0]; step('the corner pill is in the top right corner of the display', !!c && c[1] >= 0 && c[1] < 28 && c[0] > W() - 60 && c[0] + c[2] <= W(), c ? c.join(',') : 'none'); }
      await shot('capture-hidden');
      pointer(W() / 2, 0); await sleep(900);
      step('microphone in use, bar revealed: the bar\'s own pill, no second one in the corner', barShown() && pills().length === 1 && corner() === 0, `pills in a bar ${pills().length}, corner pills ${corner()}`);
      await shot('capture-revealed');
      // its panel (which apps, each with its Stop): opened, then the pointer goes down into it
      const before = names();
      if (pills()[0]) { click(P.parent.get(pills()[0]) || pills()[0]); await sleep(700); }
      step('a click on the pill opens the capture panel', names() > before, `texts naming the app ${before} -> ${names()}`);
      await shot('capture-panel-open');
      pointer(W() - 160, 90); await sleep(1300);
      step('the capture panel stays, and the bar with it, while the pointer is in the panel', barShown() && pills().length === 1 && names() > before, `bar shown ${barShown()}, pills ${pills().length}, texts naming the app ${names()}`);
      await shot('capture-panel-after');
      globalThis.__lordKey(1, 1, 'Escape', '', 'escape', 0); globalThis.__lordKey(1, 0, 'Escape', '', '', 0);
      await sleep(300);
      if (names() > before && pills()[0]) { click(P.parent.get(pills()[0]) || pills()[0]); await sleep(300); }
      pointer(W() / 2, H() / 2); await sleep(1300);
      step('the panel closed and the pointer away: the bar hides and the corner pill is back', !barShown() && corner() === 1, `bar shown ${barShown()}, corner pills ${corner()}`);
      await shot('capture-corner-back');
      // every moment has an indicator: sampled while the bar comes and goes. Counted by the nodes that exist and are
      // not under a display: none (a pill mounted in this pass has no box until the frame that draws it is laid out)
      const alive = (id) => P.parent.has(id) && !gone(id);
      const indicators = () => [...P.styles].filter(([id, st]) => ((st.borderRadius === 9 && st.width === 30 && st.height === 18) || st.width === 25.5) && alive(id)).length;
      { let worst = 9; pointer(W() / 2, 0); for (let i = 0; i < 45; i++) { await sleep(20); worst = Math.min(worst, indicators()); }
        pointer(W() / 2, H() / 2); for (let i = 0; i < 50; i++) { await sleep(20); worst = Math.min(worst, indicators()); }
        step('an indicator is on screen at every moment of the slide', worst >= 1, `fewest ${worst}`); }
      // Reduce motion (no slide): the same
      sdk.settings.set({ reduceMotion: true }); await sleep(300);
      { let worst = 9; pointer(W() / 2, 0); for (let i = 0; i < 30; i++) { await sleep(20); worst = Math.min(worst, indicators()); }
        pointer(W() / 2, H() / 2); for (let i = 0; i < 45; i++) { await sleep(20); worst = Math.min(worst, indicators()); }
        step('Reduce motion: an indicator at every moment', worst >= 1 && corner() === 1, `fewest ${worst}, corner ${corner()}`); }
      sdk.settings.set({ reduceMotion: false }); await sleep(300);
      // minimized (the bar is back for good): the bar's pill alone; then maximized in view again
      sdk.wm.minimize(find(ed).id); await sleep(900);
      step('the window minimized: the bar\'s pill, none in the corner', barShown() && pills().length === 1 && corner() === 0, `pills ${pills().length}, corner ${corner()}`);
      sdk.wm.focus(find(ed).id); await sleep(1300);
      step('the window back: hidden bar, corner pill', !barShown() && corner() === 1, `bar shown ${barShown()}, corner ${corner()}, minimized ${!!find(ed).minimized}`);
      pointer(W() / 2, H() / 2); await sleep(1100);
      sdk.markDeviceUse('editor', 'microphone', false);
      // 7. Hands' banner, its pill and the paused notice while hidden (a made-up status; no agent is connected)
      const client = { bus: ':1.7', name: 'Claude Code', exe: '/usr/bin/lordos-mcp', kind: 'claude', state: 'granted', actions: 12, level: 'approve', token: true, via: 'program=lordos-mcp parent=claude tty=pts/2', parent: '/usr/bin/claude' };
      const base = { hold: false, on: true, idle: false, qa: false, allow: [], clients: [client], motion: 'human', events: 0, cursor: 'none', turn: null, grant: null, approve: null,
        levels: { other: 'approve', claude: 'approve', alma: 'approve' },
        persist: { on: true, lockable: true, stored: true, nopassword: false, levels: { other: 'approve', claude: 'approve', alma: 'approve' }, almaUse: true, pending: null },
        alma: { use: true, level: 'approve', order: false, steps: 0, max: 12, step: null, result: null, card: null } };
      const real = lord.hands.status; let fake = null;
      lord.hands.status = () => fake || real();
      const tell = async (patch) => { fake = { ...(fake || base), ...patch }; sdk.handsStatus.set(fake); await sleep(600); };
      await tell({});
      { const id = textIds(sdk.t('hands.banner.stop'))[0], b = id ? box(id) : null;
        step('hidden bar: Hands\' whole banner shows, its Stop at the top', textIds(sdk.t('hands.banner.using', { client: 'Claude Code' })).length > 0 && !!b && b[1] >= 0 && b[1] < 60 && !barShown(), b ? b.join(',') : 'none'); }
      await shot('hands-banner-hidden');
      await tell({ idle: true });
      step('hidden bar: Hands\' idle pill shows', textIds(sdk.t('hands.banner.connected', { client: 'Claude Code' })).length > 0 && !barShown());
      await shot('hands-pill-hidden');
      await tell({ hold: true, clients: [] });
      const topBox = (label) => { const id = textIds(label)[0]; return id ? box(id) : null; };
      { const b = topBox(sdk.t('hands.paused.title')); step('hidden bar: "Hands is paused" shows, at the top of the display', !!b && b[1] >= 0 && b[1] < 60 && !barShown(), b ? b.join(',') : 'none'); }
      await shot('hands-paused-hidden');
      pointer(W() / 2, 0); await sleep(900);
      step('the edge under the paused notice still brings the bar', barShown());
      await shot('hands-paused-revealed');
      pointer(W() / 2, H() / 2); await sleep(1100);
      // the person's turn: the "Your turn" card and the waiting pill, the bar hidden
      await tell({ hold: false, clients: [client], idle: false, turn: { bus: ':1.7', message: '1. Sign in\n2. Press Done', window: '', front: '' } });
      { const b = topBox(sdk.t('hands.turn.title')); step('hidden bar: the "Your turn" card shows', !!b && b[1] >= 0 && b[1] < H() && !barShown(), b ? b.join(',') : 'none'); }
      step('hidden bar: the waiting pill with its Stop shows', textIds(sdk.t('hands.banner.stop')).length > 0);
      await shot('hands-turn-hidden');
      pointer(W() / 2, 0); await sleep(900);
      step('the bar revealed: the card and the pill are still there', barShown() && textIds(sdk.t('hands.turn.title')).length > 0 && textIds(sdk.t('hands.banner.stop')).length > 0);
      await shot('hands-turn-revealed');
      pointer(W() / 2, H() / 2); await sleep(1100);
      fake = null; lord.hands.status = real; sdk.handsStatus.set(real());
      await sleep(500);
      // 8. a status item's panel: the clipboard icon's quick panel, the pointer going down into it
      sdk.clipboard.set('a line copied earlier');
      set('clipboard', true); await sleep(600);
      pointer(W() / 2, 0); await sleep(900);
      const boards = () => [...P.styles].filter(([id, s]) => s.borderRadius === 2.5 && s.width === 12 && s.height === 14 && box(id)).map(([id]) => id);
      const b0 = boards()[0];
      step('the clipboard icon is in the revealed bar', !!b0, b0 ? box(b0).join(',') : 'none');
      if (b0) { click(P.parent.get(b0) || b0); await sleep(700); }
      const panelOpen = () => (sdk.clipboardPanel ? sdk.clipboardPanel.get() : null);
      step('a click opens its panel', panelOpen() === 'quick', String(panelOpen()));
      await shot('status-panel-open');
      pointer(W() - 200, 160); await sleep(1300);
      step('a status item\'s panel keeps the bar while the pointer is in the panel', barShown() && panelOpen() === 'quick', `bar shown ${barShown()}, panel ${String(panelOpen())}`);
      await shot('status-panel-after');
      if (sdk.clipboardPanel) sdk.clipboardPanel.set(null);
      pointer(W() / 2, H() / 2 + 2); await sleep(1300);
      step('the panel closed and the pointer away: the bar hides', !barShown());
      set('clipboard', false);
      // a button down is never the dwell: a drag held at the edge, a click there; resting there afterwards brings it
      pointer(W() / 2, 300); down(W() / 2, 300); pointer(W() / 2, 0); await sleep(900);
      step('a drag held at the top edge brings nothing', !barShown());
      up(W() / 2, 0); await sleep(100);
      pointer(W() / 2 + 40, 0); down(W() / 2 + 40, 0); await sleep(60); up(W() / 2 + 40, 0); await sleep(900);
      step('a click at the top edge brings nothing by itself', !barShown());
      pointer(W() / 2 + 41, 0); await sleep(900);
      step('resting at the edge afterwards does', barShown());
      pointer(W() / 2, H() / 2); await sleep(1300);
      // a press begun on the edge and pulled down (a finger on a touchscreen, the emulated pointer)
      pointer(W() / 2, 0); down(W() / 2, 0); pointer(W() / 2, 8); await sleep(60);
      const early = barShown();
      pointer(W() / 2, 24); await sleep(500);
      step('a press on the edge pulled down brings the bar (touch)', !early && barShown(), `early ${early}`);
      up(W() / 2, 24); pointer(W() / 2, H() / 2); await sleep(1300);
      step('and it hides when the pointer leaves', !barShown());
      // 9. a notification while hidden
      sdk.notify({ app: 'editor', title: 'A notification', body: 'While the bar is hidden.', sound: false, timeout: 4000 });
      await sleep(600);
      await shot('notification-hidden');
      await sleep(4200);
      // 10. the Overview while hidden
      sdk.openOverview(); await sleep(1200);
      step('Overview: the bar shows and nothing is resized', barShown() && areaKey() === steady && sdk.wm.frame(find(ed)).y === 0, `bar shown ${barShown()}, frame ${frameOf(find(ed))}`);
      await shot('overview');
      sdk.closeOverview(); await sleep(1300);
      step('Overview closed: the bar hides again', !barShown());
      // 11. a see-through bar revealed over the window (#313)
      // the bar's own fill: the node the search glyph hangs from that has a background the width of the display
      const barFill = () => { for (let n = searchGlyphs()[0]; n; n = P.parent.get(n)) { const st = P.styles.get(n), b = box(n); if (st && st.backgroundColor && b && b[2] >= W() - 2) return String(st.backgroundColor); } return ''; };
      pointer(W() / 2, 0); await sleep(900);
      const usual = barFill();
      pointer(W() / 2, H() / 2); await sleep(1300);
      sdk.settings.set(sdk.barLookPatch(sdk.settings.get(), 'opacity', 0)); await sleep(400);
      pointer(W() / 2, 0); await sleep(900);
      step('a see-through bar (0 %) brought over a window has the style\'s usual fill', !!usual && barFill() === usual, `usual ${usual}, now ${barFill()}`);
      await shot('revealed-opacity-0');
      sdk.settings.set(sdk.barLookPatch(sdk.settings.get(), 'opacity', 100));
      pointer(W() / 2, H() / 2); await sleep(1100);
      // 12. the Dock on the left
      sdk.settings.set({ dockPosition: 'left' }); await sleep(900);
      { const a = sdk.workAreaOf(sdk.mainDisplay()), f = sdk.wm.frame(find(ed)); step('Dock on the left: the maximized window is the work area plus the bar\'s strip', f.x === a.x && f.w === a.w && f.y === 0 && f.h === a.h + 28 && a.x > 0, frameOf(find(ed))); }
      await shot('dock-left');
      sdk.settings.set({ dockPosition: 'bottom' }); await sleep(700);
      // 13. a floating window over the maximized one, then restore
      sdk.wm.open('calculator'); await sleep(1500);
      const calc = find((x) => x.app === 'calculator');
      if (calc) { sdk.wm.move(calc.id, 300, 0); await sleep(400); step('a floating window can\'t be moved above the work area while the bar is hidden', find((x) => x.app === 'calculator').y === 28, `y ${find((x) => x.app === 'calculator').y}`); }
      const calcAt = calc ? JSON.stringify([find((x) => x.app === 'calculator').x, find((x) => x.app === 'calculator').y]) : '';
      await shot('floating-at-top');
      sdk.wm.toggleMaximize(find(ed).id); await sleep(1200);
      step('restored: the bar is back and reserved', barShown() && sdk.workAreaOf(sdk.mainDisplay()).y === 28, `area y ${sdk.workAreaOf(sdk.mainDisplay()).y}`);
      if (calc) step('restored: the floating window did not move', JSON.stringify([find((x) => x.app === 'calculator').x, find((x) => x.app === 'calculator').y]) === calcAt, calcAt);
      await shot('restored');
      if (calc) sdk.wm.close(calc.id);
      sdk.wm.minimize(find(ed).id); await sleep(500);
      // 14. a Linux window that draws its own frame: maximized, the edge, restored
      const csd = (x) => x.app === 'linux';
      for (let i = 0; i < 40 && !find(csd); i++) await sleep(250);
      if (find(csd)) {
        sdk.wm.focus(find(csd).id); await sleep(300);
        log(`STATE linux placed: ${frameOf(find(csd))}`);
        sdk.wm.toggleMaximize(find(csd).id); await sleep(1500);
        step('linux maximized: fills to the top', sdk.wm.frame(find(csd)).y === 0 && !barShown(), frameOf(find(csd)));
        await shot('linux-maximized');
        pointer(W() / 2, 0); await sleep(900);
        step('linux: the edge brings the bar, the frame stays', barShown() && sdk.wm.frame(find(csd)).y === 0, frameOf(find(csd)));
        await shot('linux-revealed');
        pointer(W() / 2, H() / 2); await sleep(1100);
        sdk.wm.toggleMaximize(find(csd).id); await sleep(1500);
        step('linux restored: the bar is back', barShown(), frameOf(find(csd)));
        await shot('linux-restored');
        set('autohide', false); await sleep(300);
        sdk.wm.toggleMaximize(find(csd).id); await sleep(1500);
        step('switch off: linux maximized below the bar', sdk.wm.frame(find(csd)).y === 28 && barShown(), frameOf(find(csd)));
        set('autohide', true); await sleep(1500);
        step('switch on with a maximized linux window: fills to the top', sdk.wm.frame(find(csd)).y === 0, frameOf(find(csd)));
        await shot('linux-switch-on');
      } else step('a Linux window (build/deco-client)', false, 'none: make build/deco-client');
    } catch (e) {
      log(`error missing (${e && e.message})`);
    }
    log('done');
  })();
})();
