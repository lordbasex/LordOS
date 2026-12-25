// driver.js — goes after the theme bundle in tests/app_scene_headless.sh bar_dock_options_scene (GitHub #313, #311,
// #314): the options of Settings → Desktop & Dock for Flow's menu bar and Dock, driven through the settings the page
// writes. Checks that nothing changes by default, that the bar's fill goes with Bar opacity at 0 % and comes back when a
// window reaches the bar (with that switch on) and with Transparency effects off, that the search button can be hidden
// and the items take the person's order with the clock still last, and that with "minimized windows in their own
// section" on each minimized window has an item in the Dock whose click restores it; and (#427) that with "Minimize on
// click" a click on the app in front minimizes it and another brings it back, while off nothing changes.
// Run it with the default theme. Screenshots: the bar and the Dock in each state. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const shownText = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id) && live(id)) return id; } return null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const press = async (id) => { const r = box(id); const [x, y] = [r[0] + r[2] / 2, r[1] + r[3] / 2]; ev('move', id, x, y); ev('down', id, x, y, 0); ev('up', id, x, y, 0); await sleep(500); };
  const W = lord.screen.width;
  // the bar: the full-width strip at the top of the display, 28 px tall
  const bars = () => [...P.styles].filter(([id]) => { const b = box(id); return b && b[1] === 0 && Math.round(b[3]) === 28 && Math.round(b[2]) === W; }).map(([id, s]) => ({ id, bg: s.backgroundColor }));
  // the minimize marks of the Dock's own section: a 2 px line with a 1 px radius, where the Dock is (the bottom edge)
  // (an app's icon may draw thin lines too: the mark is the one inside a round badge)
  const round = (id) => { const p = P.styles.get(P.parent.get(id)) || {}; return p.width > 0 && p.width === p.height && Math.abs(p.borderRadius * 2 - p.width) <= 1; };
  const marks = () => [...P.styles].filter(([id, s]) => s.height === 2 && s.borderRadius === 1 && box(id) && live(id) && round(id) && box(id)[1] > lord.screen.height - 110).map(([id]) => id);
  // a node still in the tree: its chain of parents ends where the bar's does (pre.js forgets a removed subtree's parent)
  const top = (id) => { let x = id; for (let i = 0; i < 80 && P.parent.get(x) !== undefined; i++) x = P.parent.get(x); return x; };
  let rootTop = null;
  const live = (id) => rootTop !== null && top(id) === rootTop;
  // a fill as lord-server keeps it: 0xAARRGGBB
  const alpha = (c) => (typeof c === 'number' ? (c >>> 24) : -1);
  const up = (id, k) => { let x = id; for (let i = 0; i < k && x; i++) x = P.parent.get(x); return x; };
  const set = async (patch) => { sdk.settings.set(patch); await sleep(700); };
  const mb = (extra) => ({ menuBar: { ...(sdk.settings.get().menuBar || {}), ...extra } });
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  (async () => {
    await sleep(3000);
    const usual = bars()[0];
    step('the bar is found', !!usual, usual ? String(usual.bg) : '');
    if (!usual) { log('done'); return; }
    rootTop = top(usual.id);
    const fill = usual.bg;
    const clear = () => { const b = bars()[0]; return !!b && alpha(b.bg) === 0; };
    step('by default the bar has its fill', alpha(fill) > 0, String(alpha(fill)));
    // the bar's own search button (Settings has a magnifier of its own in its search field), drawn: sdk/controls.jsx SearchGlyph's handle
    const search = () => { for (const [handle, s] of P.styles) if (s.width === 6.4 && s.height === 1.7) { const id = P.parent.get(handle); const b = id && box(id); if (b && live(id) && b[1] < 28) return id; } return null; };
    const sx0 = search() ? box(search())[0] : -1;
    step('by default the search button shows', sx0 > 0);
    const m0 = marks().length;       // other thin lines the Dock draws, if any: the section's marks are counted over them
    const mins = () => marks().length - m0;
    step('by default the Dock has no section of minimized windows', mins() === 0);
    await shot('defaults');

    // ---- #313: opacity ----
    await set(sdk.barLookPatch(sdk.settings.get(), 'opacity', 0));
    step('0 %: the bar has no fill', clear(), String(bars()[0] && bars()[0].bg));
    await shot('bar-0');
    await set(sdk.barLookPatch(sdk.settings.get(), 'opacity', 50));
    step('50 %: a thinner fill', bars()[0] && alpha(bars()[0].bg) > 0 && alpha(bars()[0].bg) < alpha(fill), String(bars()[0] && alpha(bars()[0].bg)));
    await set(sdk.barLookPatch(sdk.settings.get(), 'opacity', 0));
    await set({ effects: false });
    step('Transparency effects off: the solid bar wins', bars()[0] && alpha(bars()[0].bg) === 255, String(bars()[0] && alpha(bars()[0].bg)));
    await set({ effects: true });
    step('…and on again: clear again', clear());
    // the usual look while a window reaches the bar
    await set(sdk.barLookPatch(sdk.settings.get(), 'solidCovered', true));
    step('no window at the bar: still clear', clear());
    sdk.wm.open('calculator');
    await sleep(1200);
    const calc = sdk.wm.get('calculator');
    step('a window away from the bar: still clear', !!calc && clear());
    sdk.wm.open('settings');
    await sleep(1500);
    sdk.wm.toggleMaximize('settings');
    await sleep(900);
    step('a maximized window: the usual look is back', bars()[0] && bars()[0].bg === fill, String(bars()[0] && bars()[0].bg));
    await shot('bar-usual-under-a-window');
    sdk.wm.toggleMaximize('settings');
    await sleep(600);

    // ---- #311: hide and order ----
    await set(sdk.barLookPatch(sdk.settings.get(), 'opacity', 100));
    await set(sdk.menuBarPatch(sdk.settings.get(), 'search', false));
    step('the search button can be hidden', !search());
    await set(sdk.menuBarPatch(sdk.settings.get(), 'search', true));
    step('…and shown again in its place', !!search() && Math.abs(box(search())[0] - sx0) < 12, search() ? String(Math.round(box(search())[0])) : '');
    const rightmost = () => { let best = null; const r = sdk.direction() === 'rtl'; for (const [raw] of P.texts) { const id = P.parent.get(raw); const b = id && box(id); if (b && live(id) && b[1] < 28 && (!best || (r ? b[0] < best.x : b[0] > best.x))) best = { x: b[0], id, text: P.texts.get(raw) }; } return best; };
    const clock0 = rightmost();
    await set(mb({ order: ['search', 'bell', 'keyboard'] }));
    const sx1 = search() ? box(search())[0] : -1;
    // (right to left the bar is mirrored: first is toward the right; the clock's own width moves its neighbours a little)
    const rtl = sdk.direction() === 'rtl';
    step('with an order, search comes first of the movable items', sx1 > 0 && (rtl ? sx1 > sx0 + 20 : sx1 < sx0 - 20), `${Math.round(sx0)} -> ${Math.round(sx1)}`);
    const clock1 = rightmost();
    step('the clock stays last', !!clock0 && !!clock1 && clock1.id === clock0.id);
    await shot('bar-ordered');
    await set(sdk.barOrderReset(sdk.settings.get()));
    step('Reset Order: the bar as it was', !!search() && Math.abs(box(search())[0] - sx0) < 12);

    // ---- #314: minimized windows in their own section ----
    sdk.wm.minimize('calculator');
    await sleep(900);
    step('off: a minimized window gets no item', mins() === 0);
    await set({ dockMinimized: true });
    step('on: one item for the minimized window', mins() === 1, String(mins()));
    sdk.wm.minimize('settings');
    await sleep(900);
    step('two minimized windows: two items', mins() === 2, String(mins()));
    await shot('dock-minimized');
    const item = up(marks()[marks().length - 1], 2);
    if (item && box(item)) {
      await press(item);
      await sleep(600);
      const back = ['calculator', 'settings'].filter((id) => { const w = sdk.wm.get(id); return w && !w.minimized; });
      step('a click restores that window', back.length === 1, back.join(','));
      step('…and its item goes', mins() === 1, String(mins()));
    } else step('a click restores that window', false, 'no item');
    await set({ dockMinimized: false });
    step('off again: the section goes', mins() === 0);

    // ---- #427: Minimize on click, through the SDK's dockActivate (what Flow's Dock, Classic's taskbar, Luna and Cube call
    // on a click) against this lord-server's real window manager ----
    const entry = () => ({ id: 'app:calculator', launcherId: 'calculator', windows: sdk.windows.get().filter((w) => w.id === 'calculator') });
    const calcMin = () => !!sdk.wm.get('calculator')?.minimized;
    sdk.wm.focus('calculator');
    await sleep(600);
    step('click: calculator is in front', sdk.wm.focused() === 'calculator', String(sdk.wm.focused()));
    sdk.dockActivate(entry());
    await sleep(600);
    step('click off (the default): the app in front stays', !calcMin() && sdk.wm.focused() === 'calculator');
    await set({ dockClickMinimize: true });
    sdk.dockActivate(entry(), { toggle: false });
    await sleep(600);
    step('click on, the menu\'s Open: never minimizes', !calcMin());
    sdk.dockActivate(entry());
    await sleep(600);
    step('click on: the app in front minimizes', calcMin(), String(sdk.wm.focused()));
    await shot('dock-click-minimized');
    sdk.dockActivate(entry());
    await sleep(600);
    step('click on, again: it comes back in front', !calcMin() && sdk.wm.focused() === 'calculator', String(sdk.wm.focused()));
    await set({ dockClickMinimize: false });
    await shot('end');
    log('done');
  })();
})();
