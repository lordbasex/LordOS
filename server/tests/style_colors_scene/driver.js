// driver.js — goes after the theme bundle in tests/app_scene_headless.sh style_colors_scene (GitHub #481, a test tool,
// never shipped): the optional Style colours, driven through the settings Settings → Appearance writes.
//   - the accent border on the active window: none by default; once on, exactly one, around the focused window just
//     outside its frame, on a LordOS window, a Linux window framed by the theme and a Linux window with its own frame
//     (client.sh), following the focus and the width; just inside the frame when snapped or maximized; none in full
//     screen; in the accent, and in the person's own
//     accent once one is chosen; a preset brings the theme's back
//   - the widgets' colour: a clock widget's card as it always was by default, tinted by Style settings → Widgets color,
//     the widget's own colour over it, and back to the usual card
//   - in a theme that doesn't list the names in its theme.json "supports" (run it with workspaces): the same settings
//     change nothing at all
//   - Settings → Appearance → the style's page: General offers Widgets color and the "+" swatch (its picker opens) and
//     Windows the accent border switch only for a style that lists them
// Screenshots: each state. Lines start with "APP-SCENE"; "missing" fails the scene.
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const P = globalThis.__appScene;
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const box = (id) => { try { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; } catch (e) { return null; } };
  const top = (id) => { let x = id; for (let i = 0; i < 200 && P.parent.get(x) !== undefined; i++) x = P.parent.get(x); return x; };
  // the tree's root: the top most nodes with a box reach
  const rootTop = () => {
    const n = new Map();
    for (const [id] of P.styles) if (box(id)) { const t = top(id); n.set(t, (n.get(t) || 0) + 1); }
    let best = null, most = 0;
    for (const [t, c] of n) if (c > most) { most = c; best = t; }
    return best;
  };
  const argb = (hex) => (0xff000000 | parseInt(hex.slice(1), 16)) >>> 0;
  const near = (a, b) => Math.abs(a - b) <= 1.5;
  const set = async (patch) => { sdk.settings.set(patch); await sleep(700); };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    let ok = false;
    try {
      const id = await sdk.media.screenshot('screenshots');
      const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
      ok = !!(r && r.ok !== false);
    } catch (e) { /* noted below */ }
    log(`shot ${n} ${name} ${ok ? 'saved' : 'failed'}`);
  };
  // the accent borders on screen: nodes `bw` px wide with a border and no fill, in the tree
  const borders = (bw) => {
    const r = rootTop();
    return [...P.styles].filter(([id, s]) => s.borderWidth === bw && typeof s.borderColor === 'number' && (s.borderColor >>> 24) === 255
      && !s.backgroundColor && box(id) && top(id) === r).map(([id, s]) => ({ id, color: s.borderColor >>> 0, box: box(id) }));
  };
  const anyBorder = () => [1, 2, 3, 4, 6].some((w) => borders(w).some((b) => sdk.windows.get().some((x) => around(b, x, w) || inFrame(b, x))));
  // the border sits `bw` px outside the window's frame
  const around = (b, w, bw) => { const f = sdk.wm.frame(w); return near(b.box[0], f.x - bw) && near(b.box[1], f.y - bw) && near(b.box[2], f.w + 2 * bw) && near(b.box[3], f.h + 2 * bw); };
  // a maximized or snapped window's: just inside its frame
  const inFrame = (b, w) => { const f = sdk.wm.frame(w); return near(b.box[0], f.x) && near(b.box[1], f.y) && near(b.box[2], f.w) && near(b.box[3], f.h); };
  const ringIn = (w, bw) => { const all = borders(bw).filter((b) => sdk.windows.get().some((x) => around(b, x, bw) || inFrame(b, x))); return all.length === 1 && inFrame(all[0], w) ? all[0] : null; };
  const ringOn = (w, bw) => { const all = borders(bw).filter((b) => sdk.windows.get().some((x) => around(b, x, bw))); return all.length === 1 && around(all[0], w, bw) ? all[0] : null; };
  const find = (pick) => (sdk.windows.get() || []).find(pick);
  const texts = (test) => { const out = []; for (const [raw, x] of P.texts) if (test(x)) { const id = P.parent.get(raw); if (id && box(id)) out.push(id); } return out; };
  const click = async (id) => { const b = box(id); if (!b) return; const x = b[0] + b[2] / 2, y = b[1] + b[3] / 2; const ev = globalThis.__lordEvent; ev('move', id, x, y, 0); ev('down', id, x, y, 0); ev('up', id, x, y, 0); await sleep(700); };
  // the widgets' cards: 22 px corners with a fill, in the tree
  const cards = () => { const r = rootTop(); return [...P.styles].filter(([id, s]) => s.borderRadius === 22 && typeof s.backgroundColor === 'number' && s.width > 60 && box(id) && top(id) === r).map(([, s]) => s.backgroundColor >>> 0).sort().join(','); };

  (async () => {
    await sleep(3500);
    const me = sdk.runningTheme();
    const sup = me.supports || [];
    const opted = ['accentCustom', 'focusBorder', 'widgetColor'].every((k) => sup.includes(k));
    log(`STATE theme ${me.id} supports ${sup.join(' ')}`);
    if (me.id === 'default' || me.id === 'classic') step(`${me.id} lists accentCustom, focusBorder and widgetColor`, opted);
    else step(`${me.id} lists none of them`, !['accentCustom', 'focusBorder', 'widgetColor'].some((k) => sup.includes(k)));

    // ---- windows: a LordOS app and the two Linux windows of client.sh ----
    sdk.wm.open('calculator');
    for (let i = 0; i < 40 && !find((x) => x.app === 'calculator' || x.id === 'calculator'); i++) await sleep(250);
    const calc = () => find((x) => x.app === 'calculator' || x.id === 'calculator');
    const ssd = () => find((x) => x.args?.surface && !x.args?.csd && /Scene SSD/.test(sdk.windowTitle ? sdk.windowTitle(x) : x.title || ''))
      || find((x) => x.args?.surface && !x.args?.csd);
    const csd = () => find((x) => x.args?.surface && x.args?.csd);
    for (let i = 0; i < 40 && !(ssd() && csd()); i++) await sleep(250);
    step('the calculator and the two Linux windows are open', !!calc() && !!ssd() && !!csd(), `${!!calc()} ${!!ssd()} ${!!csd()}`);
    const W = lord.screen.width, H = lord.screen.height;
    const place = (w, i) => w && sdk.wm.setFrame(w.id, { x: Math.round(W * (0.06 + i * 0.26)), y: Math.round(H * (0.12 + i * 0.1)), w: Math.round(W * 0.34), h: Math.round(H * 0.42) });
    place(calc(), 0); place(ssd(), 1); place(csd(), 2);
    await sleep(900);
    if (calc()) sdk.wm.focus(calc().id);
    await sleep(800);
    const widgetId = sdk.addDeskWidget('clock', 's');
    await sleep(1200);
    const usualCards = cards();
    step('a clock widget is on the desktop', !!widgetId && usualCards.length > 0, usualCards);

    // ---- defaults ----
    step('by default no window has an accent border', !anyBorder());
    await shot('defaults');

    // ---- the border on the active window ----
    await set(sdk.focusBorderPatch(sdk.settings.get(), { on: true, width: 3 }));
    if (!opted) {
      step('not listed: turned on, still no border', !anyBorder());
    } else {
      const r1 = calc() && ringOn(calc(), 3);
      step('on: one 3 px border, around the focused LordOS window', !!r1, r1 ? r1.box.join(',') : JSON.stringify(borders(3).map((b) => b.box)));
      const accent0 = r1 ? r1.color : 0;
      await shot('border-calculator');
      for (const [name, w] of [['the Linux window framed by the theme', ssd], ['the Linux window with its own frame', csd]]) {
        if (!w()) { step(`it follows the focus to ${name}`, false, 'no window'); continue; }
        sdk.wm.focus(w().id);
        await sleep(900);
        const r = ringOn(w(), 3);
        step(`it follows the focus to ${name}`, !!r, r ? r.box.join(',') : JSON.stringify(borders(3).map((b) => b.box)));
        step(`…in the accent`, !!r && r.color === accent0, r ? r.color.toString(16) : '');
        await shot(name.includes('own') ? 'border-linux-csd' : 'border-linux-ssd');
      }
      await set(sdk.focusBorderPatch(sdk.settings.get(), { width: 6 }));
      step('6 px: the border grows outward', !!(csd() && ringOn(csd(), 6)) && borders(3).filter((b) => sdk.windows.get().some((x) => around(b, x, 3))).length === 0);
      // snapped to the left half: inside the frame (outside it would fall off the screen's edge or onto the window
      // beside it), then restored; maximized: inside too
      if (csd()) {
        sdk.wm.snap(csd().id, 'left'); await sleep(1000);
        const rs = csd() && csd().snapped ? ringIn(csd(), 6) : null;
        step('snapped: the border just inside the frame', !!rs, rs ? rs.box.join(',') : `snapped ${csd() && csd().snapped}`);
        await shot('border-snapped');
        sdk.wm.snap(csd().id, 'restore'); await sleep(900);
        step('…restored: outside again', !!(csd() && ringOn(csd(), 6)));
      }
      if (calc()) {
        sdk.wm.focus(calc().id); sdk.wm.toggleMaximize(calc().id); await sleep(1000);
        const rm = calc() && calc().maximized ? ringIn(calc(), 6) : null;
        step('maximized: the border just inside the frame', !!rm, rm ? rm.box.join(',') : `maximized ${calc() && calc().maximized}`);
        await shot('border-maximized');
        sdk.wm.toggleMaximize(calc().id); await sleep(900);
      }
      // full screen: nothing to tell it from
      if (calc()) {
        sdk.wm.focus(calc().id); await sleep(500);
        sdk.wm.setFullscreen ? sdk.wm.setFullscreen(calc().id, true) : null;
        await sleep(1000);
        if (calc() && calc().fullscreen) {
          step('full screen: no border', !anyBorder());
          sdk.wm.setFullscreen(calc().id, false);
          await sleep(1000);
        }
      }
      // the person's own accent
      if (calc()) { sdk.wm.focus(calc().id); await sleep(700); }
      await set(sdk.accentCustomPatch('#ff00aa'));
      const rc = calc() && ringOn(calc(), 6);
      step('a colour of one\'s own: the border takes it', !!rc && rc.color === argb('#ff00aa'), rc ? rc.color.toString(16) : '');
      await shot('custom-accent');
      await set(sdk.accentPresetPatch(sdk.settings.get().accent || null));
      const rp = calc() && ringOn(calc(), 6);
      step('a preset: the theme\'s accent again', !!rp && rp.color === accent0, rp ? rp.color.toString(16) : '');
      await set(sdk.focusBorderPatch(sdk.settings.get(), { on: false }));
      step('off again: no border', !anyBorder());
    }

    // ---- the widgets' colour ----
    await set({ widgetColor: 'green' });
    const green = cards();
    if (!opted) {
      step('not listed: Widgets color changes no card', green === usualCards, green);
      await set(sdk.accentCustomPatch('#ff00aa'));
      sdk.wm.focus(calc() ? calc().id : '');
      await set(sdk.focusBorderPatch(sdk.settings.get(), { on: true, width: 3 }));
      step('not listed: a colour of one\'s own and the border change nothing', !anyBorder() && cards() === usualCards);
      await shot('not-listed');
    } else {
      step('Widgets color: the card is tinted', green !== usualCards && green.length > 0, `${usualCards} → ${green}`);
      await shot('widgets-green');
      if (widgetId) sdk.setDeskWidget(widgetId, { opts: { color: 'pink' } });
      await sleep(800);
      const pink = cards();
      step('the widget\'s own colour comes first', pink !== green && pink !== usualCards, pink);
      await shot('widget-pink');
      if (widgetId) sdk.setDeskWidget(widgetId, { opts: { color: null } });
      await set({ widgetColor: null });
      step('Automatic again: the usual card', cards() === usualCards, cards());
    }
    await set({ accentCustom: null, focusBorder: null, widgetColor: null });

    // ---- Settings → Appearance → the style's page: the rows only where the style lists them ----
    for (const w of [calc(), ssd(), csd()]) if (w) sdk.wm.minimize(w.id);
    sdk.wm.open('settings', { args: { section: 'appearance' } });
    await sleep(2500);
    const sw = find((x) => x.app === 'settings');
    if (sw) { sdk.wm.setFrame(sw.id, { x: 20, y: 36, w: Math.min(W - 40, 1180), h: H - 140 }); sdk.wm.focus(sw.id); }
    await sleep(1800);
    const gear = texts((x) => x.startsWith('⚙'))[0];
    if (gear) await click(gear);
    await sleep(1500);
    const shows = (k) => texts((x) => x === sdk.t(k)).length > 0;
    step('the style\'s page is open', shows('shell.cc.accent') || shows('settings.mode'));
    step(opted ? 'General: Widgets color is offered' : 'General: no Widgets color', shows('settings.appearance.widgetColor') === opted);
    // the "+" of the accent row: a 20 px round swatch (Appearance.jsx Swatch)
    const plus = texts((x) => x === '+').find((id) => { const p = P.parent.get(id), st = P.styles.get(p) || {}; return st.width === 20 && st.height === 20 && st.borderRadius === 10; });
    log(`STATE plus ${plus && box(plus) ? box(plus).join(',') : 'none'}`);
    step(opted ? 'General: the "+" swatch is offered' : 'General: no "+" swatch', !!plus === opted);
    if (plus) { await click(plus); await sleep(900); step('"+" opens the picker with its hex field', shows('settings.appearance.accentHex')); }
    await shot('settings-general');
    const tab = texts((x) => x === sdk.t('settings.appearance.tab.windows'))[0];
    if (tab) await click(tab);
    await sleep(1200);
    step(opted ? 'Windows: the accent border switch is offered' : 'Windows: no accent border switch', shows('settings.appearance.focusBorder') === opted);
    await shot('settings-windows');
    await shot('end');
    log('done');
  })();
})();
