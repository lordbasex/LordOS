// driver.js — goes after Lord Classic's bundle in tests/app_scene_headless.sh classic_deskicons_scene SHOTS classic [en|ar]:
// the desktop icons as the theme places them (themes/classic/index.jsx, deskicons.js). On by default with Home and
// Trash; inside the main display's work area (never under the taskbar); around a desktop widget; from the start edge
// (the right one in Arabic); the empty-space menu merges Classic's items; Show desktop (❖D) gives the icons the
// keyboard; turned off, they go and the theme's own wallpaper menu is back. Lines start with "APP-SCENE".
(function () {
  const sdk = globalThis.__lordos.require('@lordos/sdk');
  const React = globalThis.__lordos.require('react');
  const P = globalThis.__appScene;
  const F = globalThis.L_files || {};
  const S = globalThis.L_shell || {};
  const log = (s) => lord.log(`APP-SCENE ${s}`);
  const sleep = (ms) => new Promise((r) => setTimeout(r, ms));
  const box = (id) => { const l = lord.getLayout(id); return l && l[2] > 0 && l[3] > 0 ? l : null; };
  const ev = (type, id, x, y, b = 0) => globalThis.__lordEvent(type, id, x, y, b);
  const textId = (label) => { for (const [raw, s] of P.texts) if (s === label) { const id = P.parent.get(raw); if (id && box(id)) return id; } return null; };
  const step = (what, ok, extra) => log(`${what} ${ok ? 'done' : 'missing'}${extra ? ` (${extra})` : ''}`);
  const key = (code, k, ch = '', flags = 0) => { globalThis.__lordKey(code, 1, k, ch, ch, flags); globalThis.__lordKey(code, 0, k, '', '', flags); };
  const overlap = (a, b) => a[0] < b.x + b.w && b.x < a[0] + a[2] && a[1] < b.y + b.h && b.y < a[1] + a[3];
  const inside = (a, r) => a[0] >= r.x - 1 && a[1] >= r.y - 1 && a[0] + a[2] <= r.x + r.w + 1 && a[1] + a[3] <= r.y + r.h + 1;
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };
  const ARABIC = 'تقرير.txt';
  const NAMES = ['notes.txt', 'report.pdf', 'budget.csv', 'Photos', ARABIC];
  // an icon's whole box: the label's node, then the icon's own (the label hangs from it)
  const shown = (label) => { let k = 0; for (const [raw, x] of P.texts) if (x === label && box(P.parent.get(raw) || 0)) k++; return k; };
  const iconBox = (label) => { const l = textId(label); const b = l && P.parent.get(l); return b ? box(b) : null; };

  (async () => {
    await sleep(2500);
    const rtl = sdk.direction() === 'rtl';
    const m = sdk.mainDisplay();
    const area = sdk.workAreaOf(m);
    // a widget at the start corner, where the first icons would go: the icons flow around it
    const W = { x: rtl ? area.x + area.w - 16 - 280 : area.x + 16, y: area.y + 16, w: 280, h: 240 };
    sdk.registerWidgetType('sceneblock', ({ widget }) => React.createElement(sdk.View, { style: { position: 'absolute', left: widget.x, top: widget.y, width: widget.w, height: widget.h, backgroundColor: 'rgba(40,40,48,0.85)', borderRadius: 12 } }));
    sdk.setWidgets('sceneblock', [{ id: 'b', ...W }]);
    await sleep(3000);

    step('on by default in Lord Classic', sdk.deskIconsPrefs().on === true);
    const boxes = NAMES.map(iconBox);
    step('the Desktop folder is drawn', boxes.every(Boolean), NAMES.filter((x, i) => !boxes[i]).join(','));
    step('dot files are left out', !textId('.hidden'));
    const home = iconBox(S['deskIcons.place.home']), trash = iconBox(S['deskIcons.place.trash']);
    step('places: Home and Trash', !!home && !!trash);
    const all = [...boxes, home, trash].filter(Boolean);
    step('inside the work area (not under the taskbar)', all.length && all.every((b) => inside(b, area)), JSON.stringify(area));
    step('no icon on the widget', all.length && all.every((b) => !overlap(b, W)));
    let crossed = 0;
    for (let i = 0; i < all.length; i++) for (let j = i + 1; j < all.length; j++) if (overlap(all[i], { x: all[j][0], y: all[j][1], w: all[j][2], h: all[j][3] })) crossed++;
    step('no two icons overlap', crossed === 0, `${crossed}`);
    const mid = area.x + area.w / 2;
    step(rtl ? 'from the right edge in right to left' : 'from the left edge', all.length && all.every((b) => (rtl ? b[0] > mid : b[0] + b[2] < mid)));
    await shot('icons');

    // the empty-space menu: the SDK's items, then Classic's, then Change Wallpaper… once
    const l = textId('notes.txt');
    let catcher = l;
    while (catcher && !(box(catcher) && box(catcher)[2] > 500)) catcher = P.parent.get(catcher);
    const cb = catcher ? box(catcher) : null;
    if (cb) { const x = cb[0] + cb[2] / 2, y = cb[1] + cb[3] - 60; ev('move', catcher, x, y); ev('down', catcher, x, y, 2); ev('up', catcher, x, y, 2); await sleep(700); }
    step('the menu has New Folder', !!textId(F['menu.newFolder']));
    step('the menu has Classic\'s items', !!textId(S['classic.personalize']) && !!textId(S['classic.displaySettings']) && !!textId(S['widgets.add']));
    step('one wallpaper item', shown(S['deskIcons.changeWallpaper']) === 1, `${shown(S['deskIcons.changeWallpaper'])}`);
    await shot('menu');
    key(1, 'Escape');
    await sleep(400);

    // Show desktop (❖D) with a window open: the window goes and the icons have the keyboard
    sdk.wm.open('settings', { args: { section: 'dock', nonce: Date.now() } });
    await sleep(3000);
    step('a window has the keyboard', sdk.desktopFocus.get() === false && !!sdk.wm.focused());
    key(32, 'd', 'd', 16);
    await sleep(1200);
    step('Show desktop gives the icons the keyboard', sdk.desktopFocus.get() === true, `${sdk.wm.focused()}`);
    key(108, 'ArrowDown');
    await sleep(300);
    step('the arrows then move on the desktop', sdk.deskSelection.get().keys.length === 1, sdk.deskSelection.get().keys.join());
    await shot('show desktop');

    // off for this theme: the icons go, and a right click shows the theme's own menu with its Wallpaper item
    for (const w of sdk.windows.get()) sdk.wm.close(w.id);
    sdk.setDeskIconsPrefs({ on: false });
    await sleep(1500);
    step('turned off, no icons', !textId('notes.txt') && !textId(S['deskIcons.place.home']));
    // the wallpaper: a node the size of the display with nothing hanging from it (the first one that opens a menu)
    const parents = new Set(P.parent.values());
    const at = [m.x + m.w / 2, m.y + m.h / 2];
    const before = shown(S['classic.displaySettings']);
    let wall = null;
    for (const [id] of P.parent) {
      const b = box(id);
      if (!b || b[0] !== m.x || b[1] !== m.y || b[2] !== m.w || b[3] !== m.h || parents.has(id) || P.texts.has(id)) continue;
      ev('move', id, ...at); ev('down', id, ...at, 2); ev('up', id, ...at, 2);
      await sleep(700);
      if (shown(S['classic.displaySettings']) > before) { wall = id; break; }
    }
    step('the theme\'s own menu is back', !!wall && shown(S['desktop.wallpaper']) > 0 && shown(S['deskIcons.settings']) === 0,
      `wall=${wall} wp=${shown(S['desktop.wallpaper'])} ds=${shown(S['deskIcons.settings'])}`);
    await shot('off');
    log('done');
  })();
})();
