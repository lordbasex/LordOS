// driver.js — goes after the theme bundle in tests/app_scene_headless.sh fullscreen_linux_headless_scene (a test tool,
// never shipped): (0.8.10, phase C) a Linux app's own full screen in a desktop of its own, in a real headless
// session with a real Wayland client (client.sh: build/deco-client fullscreen, a "video" that asks for full screen at
// 8 s). Run it with default, classic and luna. The window goes full screen by itself; its desktop of its own comes into
// view and the bars give way; the pointer at the top and the bottom edge brings them back, drawn by lord-server over
// the app (the band from the Dock's layer, wl.c wl_set_fs_desktop); a capture's pill flashes for 3 s and Hands' banner
// stays above it; the Overview opens over it; ❖⌃← goes home (the app waits full screen), ❖⌃→ comes back; the Overview
// card's × ends its full screen. A screenshot of each. Lines start with "APP-SCENE".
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
  const W = () => lord.screen.width, H = () => lord.screen.height;
  const theme = (() => { try { return sdk.themes.current(); } catch (e) { return ''; } })();
  const vid = () => (sdk.windows.get() || []).find((w) => w.args?.appId === 'mpv');
  // the bar's magnifiers, drawn (sdk/controls.jsx SearchGlyph, #589): the box that holds the handle, 6.4 × 1.7
  const searchGlyphs = () => [...P.styles].filter(([id, s]) => s.width === 6.4 && s.height === 1.7 && box(id)).map(([id]) => P.parent.get(id));
  const barTop = () => searchGlyphs().some((id) => { const b = box(id); return b && b[1] >= 0 && b[1] < 30; });
  (async () => {
    try {
      for (let i = 0; i < 40 && !vid(); i++) await sleep(250);
      step('the video player\'s window opens', !!vid());
      await sleep(800);
      await shot('window');
      const home = sdk.activeDesktop.get();
      for (let i = 0; i < 60 && !(vid()?.args?.fullscreenRect); i++) await sleep(250);
      await sleep(1200);
      const T = sdk.activeDesktop.get();
      step('it went full screen by itself (lord-server\'s)', !!vid()?.args?.fullscreenRect && lord.wayland.fullscreen());
      step('a desktop of its own, in view', T < 0 && sdk.desktopStrip.get().includes(T) && vid()?.desktop === T, JSON.stringify(sdk.desktopStrip.get()));
      step('named after the app', !!sdk.desktopName(T), sdk.desktopName(T));
      step('the bars give way on its display', sdk.fullscreenBarIds().length === 1);
      if (theme === 'default') step('Flow: the menu bar is out of view', !barTop());
      pointer(W() / 2, H() / 2);
      await shot('fullscreen');
      // the edges: lord-server draws the bars over the app (the band from the Dock's layer)
      pointer(W() / 2, 0);
      await sleep(1000);
      if (theme === 'default') step('Flow: the top edge brings the menu bar over the app', barTop());
      await shot('top-edge');
      pointer(W() / 2, H() / 2);
      await sleep(1300);
      pointer(W() / 2, H() - 1);
      await sleep(1000);
      await shot('bottom-edge');
      pointer(W() / 2, H() / 2);
      await sleep(1300);
      // a capture starts: the pill for 3 s over the app (fs-pill's rule), then Hands' banner
      sdk.markDeviceUse('calculator', 'microphone', true);
      await sleep(600);
      await shot('capture-pill-flash');
      await sleep(3200);
      await shot('capture-pill-after-3s');
      // (maintainer's decision) the bar brought back at the top edge has its own indicator: the corner pill steps aside
      pointer(W() / 2, 0);
      await sleep(1300);
      if (theme === 'default') step('Flow: the bar in view over the app with a capture running (the screenshot shows one indicator)', barTop());
      await shot('top-edge-capture-one-indicator');
      pointer(W() / 2, H() / 2);
      await sleep(1300);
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
      // the Overview opens over it (the app is put aside meanwhile)
      sdk.openOverview();
      await sleep(1200);
      step('the Overview opens on its desktop, its card in the strip', !!sdk.overview.get() && (sdk.overview.get().strip?.cards || []).some((c) => c.id === T));
      await shot('overview');
      sdk.closeOverview();
      await sleep(1500);
      step('closed: the app full screen again on its desktop', !!vid()?.args?.fullscreenRect && sdk.activeDesktop.get() === T);
      // the desktop keys (Luna: a taskbar button)
      if (theme === 'luna') sdk.wm.focus((sdk.windows.get() || []).find((w) => w.desktop === home && !w.args?.notice)?.id || ''); else key(105, 'ArrowLeft', 2 | 16);
      await sleep(1500);
      if (theme !== 'luna') step('❖⌃← goes home; its desktop stays while it waits', sdk.activeDesktop.get() === home && sdk.transientDesktops.get().length === 1);
      await shot('home');
      if (theme !== 'luna') {
        key(106, 'ArrowRight', 2 | 16);
        await sleep(1500);
        step('❖⌃→ comes back, the app full screen again', sdk.activeDesktop.get() === T && !!vid()?.args?.fullscreenRect);
      } else { sdk.switchDesktop(T); await sleep(1500); }
      // the Overview card's ×: LordOS ends its full screen
      sdk.wm.setFullscreen(vid().id, false);
      await sleep(1500);
      step('the card\'s ×: out of full screen, its desktop gone, home in view',
        !vid()?.args?.fullscreenRect && sdk.transientDesktops.get().length === 0 && sdk.activeDesktop.get() === home && !lord.wayland.fullscreen());
      await shot('left');
      log('done');
    } catch (e) { log(`error ${e && e.stack}`); log('done'); }
  })();
})();
