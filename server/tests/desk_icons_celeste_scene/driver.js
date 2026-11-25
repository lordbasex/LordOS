// driver.js — goes after the Lord Celeste bundle in tests/app_scene_headless.sh desk_icons_celeste_scene (run it with
// the celeste theme, in a left-to-right and a right-to-left language): the desktop icons are drawn inside the frame,
// from the start edge, around a desktop widget, clear of the hover edges while those are on (themes/celeste/model.js
// hoverObstacles) and over them once they are off; the empty-space menu merges the SDK's items with Celeste's own.
// Lines start with "APP-SCENE" in the shell log.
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
  const meets = (a, b) => a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
  const R = (l) => ({ x: l[0], y: l[1], w: l[2], h: l[3] });
  // an icon's cell: the first node up from its label at least a small cell wide and tall
  const iconBox = (name) => {
    let id = textId(name);
    while (id && !(box(id) && box(id)[2] >= 70 && box(id)[3] >= 70)) id = P.parent.get(id);
    return id ? R(box(id)) : null;
  };
  let n = 0;
  const shot = async (name) => {
    n++;
    await sleep(500);
    const id = await sdk.media.screenshot('screenshots');
    const r = id ? await sdk.media.saveImage(id, `${lord.fs.home()}/shot-${n}.png`, { format: 'png' }) : null;
    log(`shot ${n} ${name} ${r && r.ok !== false ? 'saved' : 'failed'}`);
  };

  (async () => {
    await sleep(2500);
    const home = lord.fs.home();
    const desk = `${home}/Desktop`;
    const rtl = sdk.direction() === 'rtl';
    const d = sdk.mainDisplay();
    const area = sdk.workAreaOf(d);
    step('the work area is inside the frame', area.x > d.x && area.y > d.y && area.x + area.w < d.x + d.w, JSON.stringify(area));

    // a widget where the first icons would go: they flow around it
    const wrect = { x: rtl ? area.x + area.w - 12 - 200 : area.x + 12, y: area.y + 120, w: 200, h: 150 };
    sdk.registerWidgetType('sceneblock', ({ widget: w }) => React.createElement(sdk.View, {
      style: { position: 'absolute', left: w.x, top: w.y, width: w.w, height: w.h, borderRadius: 18, backgroundColor: 'rgba(30,30,40,0.85)' } }));
    sdk.setWidgets('sceneblock', [{ id: 'one', ...wrect }]);
    step('icons are off by default in Celeste', !sdk.deskIconsPrefs().on);
    sdk.setDeskIconsPrefs({ on: true });
    await sleep(3000);

    const names = ['notes.txt', 'Photos', 'report.pdf'];
    const boxes = names.map(iconBox);
    step('the Desktop folder is drawn', boxes.every(Boolean), names.filter((x, i) => !boxes[i]).join());
    const got = boxes.filter(Boolean);
    step('icons stay inside the frame', got.length > 0 && got.every((b) => b.x >= area.x && b.y >= area.y && b.x + b.w <= area.x + area.w && b.y + b.h <= area.y + area.h));
    step('icons flow around the widget', got.length > 0 && got.every((b) => !meets(b, wrect)));
    const startGap = got.length ? (rtl ? area.x + area.w - Math.max(...got.map((b) => b.x + b.w)) : Math.min(...got.map((b) => b.x)) - area.x) : -1;
    step('icons start at the start edge', startGap >= 0 && startGap < 40, `gap ${startGap}`);
    await shot('icons');
    const nt = textId('notes.txt');
    if (nt) { const l = box(nt); const x = l[0] + l[2] / 2, y = l[1] + l[3] / 2; ev('move', nt, x, y); ev('down', nt, x, y); ev('up', nt, x, y); await sleep(400); }
    step('a click selects with the scheme\'s pill', sdk.deskSelection.get().keys.join() === 'notes.txt', sdk.deskSelection.get().keys.join());
    await shot('selected');

    // the empty-space menu: the SDK's items, then Celeste's, then Change Wallpaper… and Desktop Settings…
    let catcher = textId('notes.txt');
    while (catcher && !(box(catcher) && box(catcher)[2] > 500)) catcher = P.parent.get(catcher);
    const cb = catcher ? box(catcher) : null;
    if (cb) {
      const x = rtl ? cb[0] + 300 : cb[0] + cb[2] - 300, y = cb[1] + cb[3] - 200;
      ev('move', catcher, x, y); ev('down', catcher, x, y, 2); ev('up', catcher, x, y, 2);
      await sleep(700);
    }
    step('the menu has New Folder', !!textId(F['menu.newFolder']));
    step("the menu has Celeste's own items", !!textId(S['celeste.bar.dashboard']) && !!textId(S['celeste.action.scheme']));
    step('the menu ends with the wallpaper and the desktop settings', !!textId(S['deskIcons.changeWallpaper']) && !!textId(S['deskIcons.settings']));
    const wallItems = [...P.texts].filter(([raw, x]) => x === S['deskIcons.changeWallpaper'] && P.parent.get(raw) && box(P.parent.get(raw))).length;
    step('Change Wallpaper… shows once', wallItems === 1, `${wallItems}`);
    await shot('menu');
    globalThis.__lordKey(1, 1, 'Escape', '', '', 0); globalThis.__lordKey(1, 0, 'Escape', '', '', 0);
    await sleep(500);

    // fill the grid at the extra large size: the hover edges' cells stay empty
    for (let i = 1; i <= 28; i++) lord.fs.write(`${desk}/file-${String(i).padStart(2, '0')}.txt`, `${i}\n`);
    sdk.setDeskIconsPrefs({ size: 'xl' });
    await sleep(4500);
    const fr = { x: rtl ? d.x + 10 : d.x + 56, w: d.w - 66 };               // model.js frameGeom inner (FRAME 10, BAR_W 56)
    const cx = Math.round(fr.x + fr.w / 2);
    const topEdge = { x: cx - 120, y: area.y, w: 240, h: 152 + 12 };
    const endTop = { x: rtl ? area.x : area.x + area.w - 152, y: d.y + 10, w: 152, h: 160 };
    const all = ['notes.txt', 'Photos', 'report.pdf', ...Array.from({ length: 28 }, (_, i) => `file-${String(i + 1).padStart(2, '0')}.txt`)];
    const shown = all.map(iconBox).filter(Boolean);
    step('more files are drawn, the rest behind the +N tile', shown.length >= 12 && !!textId(S['deskIcons.moreHint']), `${shown.length} shown`);
    step('no icon under the top hover edge', shown.every((b) => !meets(b, topEdge)));
    step('no icon under the sidebar hover edge', shown.every((b) => !meets(b, endTop)));
    step('still around the widget', shown.every((b) => !meets(b, wrect)));
    await shot('hover edges kept clear');

    // hover edges off: their cells are used too
    const s0 = sdk.settings.get();
    sdk.settings.set(sdk.themeOptionPatch(s0, 'celeste', 'hover', false));
    await sleep(2500);
    const shown2 = all.map(iconBox).filter(Boolean);
    step('with the hover edges off, icons use the top centre', shown2.some((b) => meets(b, topEdge)), `${shown2.length} shown`);
    await shot('hover edges off');

    log('done');
  })();
})();
