// driver.js — goes after the theme bundle in tests/app_scene_headless.sh fullscreen_desktops_headless_scene (a test tool,
// never shipped): (0.8.10) full screen in its own desktop in a real headless session, any official theme (run it
// with default, classic and luna; workspaces keeps full screen in place). The Text Editor and the Calculator open; the
// Text Editor goes full screen from the Window menu's path (wm.toggleFullScreen): its own desktop, named after it, in
// view, the bars away; the pointer at the top and the bottom edge brings the menu bar, the Dock or the taskbar back
// over it; a capture indicator and Hands' banner stay above it; the Overview's strip shows its card; ❖⌃← goes home and
// ❖⌃→ comes back; ❖⌃F leaves, the window back with its frame. A screenshot of each. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const gone = (id) => { for (let n = id, i = 0; n && i < 64; n = P.parent.get(n), i++) if ((P.styles.get(n) || {}).display === 'none') return true; return false; };
  const box = (id) => { try { if (gone(id)) return null; const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const textIds = (label) => { const out = []; for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const pointer = (x, y) => ev('move', 0, x, y);
  const key = (code, k, mods) => { globalThis.__lordKey(code, 1, k, '', k.toLowerCase(), mods); globalThis.__lordKey(code, 0, k, '', '', mods); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(800);
    let ok = false;
    try {
      const id = await sdk.media.screenshot('screenshots');
      const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
      ok = !!(r && r.ok !== false);
    } catch (e) { log(`shot ${n} ${name} error ${e && e.message}`); }
    log(`shot ${n} ${name} ${ok ? 'saved' : 'failed'}`);
  };
  const find = (pick) => (sdk.windows.get() || []).find(pick);
  const W = () => lord.screen.width, H = () => lord.screen.height;
  const theme = (() => { try { return sdk.themes.current(); } catch (e) { return ''; } })();
  // something of the theme's bar laid out inside a band of the screen: Flow's menu bar search glyph at the top, its Dock's
  // or a taskbar's at the bottom (any laid-out node whose box sits in that band, from the bar's layer)
  const clockShown = () => textIds(sdk.menuClock ? sdk.menuClock(new Date()) : '').length > 0;
  // the bar's magnifiers, drawn (sdk/controls.jsx SearchGlyph, #589): the box that holds the handle, 6.4 × 1.7
  const searchGlyphs = () => [...P.styles].filter(([id, s]) => s.width === 6.4 && s.height === 1.7 && box(id)).map(([id]) => P.parent.get(id));
  const barTop = () => searchGlyphs().some((id) => { const b = box(id); return b && b[1] >= 0 && b[1] < 30; });
  (async () => {
    try {
      await sleep(3500);
      sdk.wm.open('calculator');
      await sleep(900);
      sdk.wm.open('editor');
      for (let i = 0; i < 20 && !find((w) => w.app === 'editor'); i++) await sleep(250);
      await sleep(1200);
      const ed = find((w) => w.app === 'editor');
      step('open the Text Editor and the Calculator', !!ed && !!find((w) => w.app === 'calculator'));
      const frame0 = ed ? `${ed.x},${ed.y},${ed.w},${ed.h}` : '';
      pointer(W() / 2, H() / 2);
      await shot('desktop');
      // 1. Enter Full Screen (the Window menu's item, ❖⌃F and the maximize menu share wm.toggleFullScreen)
      const item = sdk.windowMenuItems(ed.id).find((i) => i && i.hint === '❖⌃F');
      step('the Window menu offers Enter Full Screen', !!item && item.label === sdk.t('shell.window.enterFullScreen') && !item.disabled, item && item.label);
      item.onClick();
      await sleep(1200);
      const T = sdk.activeDesktop.get();
      const own = theme !== 'workspaces';
      if (!own) {
        step('Workspaces: full screen in place, no desktop of its own', T > 0 && !!find((w) => w.app === 'editor')?.fullscreen && sdk.transientDesktops.get().length === 0);
        await shot('workspaces-in-place');
        sdk.wm.toggleFullScreen(ed.id);
        await sleep(600);
        log('done');
        return;
      }
      step('its own desktop, in view', T < 0 && sdk.desktopStrip.get().length === 2 && sdk.desktopStrip.get()[1] === T, JSON.stringify(sdk.desktopStrip.get()));
      step('named after the app', sdk.desktopName(T) === sdk.appName(sdk.getApp('editor')), sdk.desktopName(T));
      step('the kept count is unchanged', sdk.desktopList.get().length === 1 && (sdk.settings.get().desktopCount ?? 1) === 1);
      step('the bars give way on its display', sdk.fullscreenBarIds().length === 1, JSON.stringify(sdk.fullscreenBarIds()));
      if (theme === 'default') step('Flow: the menu bar is out of view', !barTop());
      await shot('fullscreen');
      // 2. the edges bring the bars back
      if (theme === 'default' || theme === 'classic' && sdk.dockPrefs(sdk.settings.get()).taskbarPosition === 'top') {
        pointer(W() / 2, 0);
        await sleep(900);
        if (theme === 'default') step('Flow: the pointer at the top edge brings the menu bar back over it', barTop());
        await shot('top-edge');
        pointer(W() / 2, H() / 2);
        await sleep(1200);
        if (theme === 'default') step('Flow: it goes again when the pointer leaves', !barTop());
      }
      pointer(W() / 2, H() - 1);
      await sleep(900);
      await shot('bottom-edge');
      pointer(W() / 2, H() / 2);
      await sleep(1000);
      // 3. the capture indicator and Hands' banner stay above it (a made-up microphone use and a made-up agent)
      sdk.markDeviceUse('calculator', 'microphone', true);
      await sleep(700);
      await shot('capture-pill');
      sdk.markDeviceUse('calculator', 'microphone', false);
      const client = { bus: ':1.7', name: 'Claude Code', exe: '/usr/bin/lordos-mcp', kind: 'claude', state: 'granted', actions: 3, level: 'approve', token: true };
      P.fake = { hold: false, on: true, idle: false, qa: false, allow: [], clients: [client], motion: 'human', events: 0, cursor: 'none', turn: null, grant: null, approve: null,
        levels: { other: 'approve', claude: 'approve', alma: 'approve' }, persist: { on: true, levels: {} }, alma: { use: false } };
      if (sdk.handsStatus) sdk.handsStatus.set(P.fake);
      await sleep(900);
      await shot('hands-banner');
      P.fake = null;
      if (sdk.handsStatus) sdk.handsStatus.set({ on: false, clients: [] });
      await sleep(500);
      // 4. the Overview shows its card
      sdk.openOverview();
      await sleep(900);
      step('the Overview\'s strip has its card', (sdk.overview.get()?.strip?.cards || []).some((c) => c.id === T));
      await shot('overview');
      sdk.closeOverview();
      await sleep(600);
      // 5. ❖⌃← goes home, ❖⌃→ comes back (the desktops' own keys)
      // (Luna has no desktop keys, Overview or swipe of its own: its taskbar's buttons are the way, wm.focus)
      if (theme === 'luna') sdk.wm.focus(find((w) => w.app === 'calculator').id); else key(105, 'ArrowLeft', 2 | 16);
      await sleep(900);
      step(theme === 'luna' ? 'the Calculator\'s taskbar button goes home' : '❖⌃← goes home', sdk.activeDesktop.get() === sdk.desktopList.get()[0]);
      await shot('home');
      if (theme === 'luna') sdk.wm.focus(ed.id); else key(106, 'ArrowRight', 2 | 16);
      await sleep(900);
      step(theme === 'luna' ? 'the Text Editor\'s taskbar button comes back to it' : '❖⌃→ comes back to it', sdk.activeDesktop.get() === T);
      // 6. ❖⌃F leaves: the window back with its frame, the desktop gone
      key(33, 'F', 2 | 16);
      await sleep(1200);
      const back = find((w) => w.app === 'editor');
      step('❖⌃F leaves full screen', !back.fullscreen && sdk.transientDesktops.get().length === 0 && sdk.activeDesktop.get() === sdk.desktopList.get()[0]);
      step('the window has its frame back', `${back.x},${back.y},${back.w},${back.h}` === frame0, `${back.x},${back.y},${back.w},${back.h}`);
      await shot('left');
      log('done');
    } catch (e) { log(`error ${e && e.stack}`); log('done'); }
  })();
})();
